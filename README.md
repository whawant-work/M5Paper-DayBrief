# M5Paper DayBrief

M5Paper가 매일 아침 Google Calendar 일정, 기상청 단기예보, 현재 주요
뉴스와 띠별 운세를 한 화면에 표시합니다. 데이터 중계 서버 없이 기기가 각
서비스에 직접 접속하며, 대기 중에는 deep sleep과 전자종이 화면 유지를
사용합니다.

## 주요 기능

- 매일 오전 6시 이후 첫 자동 기회에 전체 브리핑 갱신
- Google Calendar에서 선택한 달력의 당일 일정과 비 URL 장소 통합
- 기상청 단기예보의 19~21시 종합 날씨, 구간 평균·최저·최고 기온,
  최대 강수확률과 grayscale 날씨 아이콘 표시
- 전체 브리핑 갱신 시 Google News 한국 RSS의 최신 주요뉴스 수집
- 출생연도와 날짜로 결정되는 띠별 로컬 운세
- 매시 00분과 30분의 일반 wake에서 배터리 잔량·전압만 부분 갱신
- 휠 중앙 클릭으로 조작 모드 진입, Up/Down으로 다음 날/전날 이동
- API별 오류 격리, LittleFS 캐시, 자동 갱신 실패의 15/30/60분 재시도
- 대기 중 GPIO38 중앙 버튼과 RTC timer를 사용하는 deep sleep

## 1. 설정 파일

WiFi와 공공데이터포털 서비스 키 파일을 만듭니다.

```sh
cp include/secrets.example.h include/secrets.h
```

`include/secrets.h`를 설정합니다. 공공데이터포털에서는 일반 인증키
`Decoding` 값을 사용하며, 펌웨어가 URL encoding을 수행합니다.

```cpp
#pragma once

#define WIFI_SSID "your-wifi"
#define WIFI_PASSWORD "your-password"
#define KMA_SERVICE_KEY "decoded-data-go-kr-service-key"

#define WEATHER_NX 62
#define WEATHER_NY 119
#define WEATHER_LOCATION_NAME "동탄2동"

#define BIRTH_YEAR 1990
```

기상청 격자 좌표 `WEATHER_NX`, `WEATHER_NY`는 사용할 읍·면·동의 단기예보
격자 좌표로 변경해야 합니다. 허용 범위는 각각 `1~149`, `1~253`이며,
설정을 생략했을 때의 기본값 `60, 127`과 `서울`은 예시일 뿐입니다.

설정 파일과 OAuth 결과는 Git에서 제외됩니다.

## 2. Google Calendar OAuth

1. Google Cloud 프로젝트를 만들고 Google Calendar API를 활성화합니다.
2. OAuth 동의 화면을 설정합니다.
3. OAuth 클라이언트를 `Desktop app` 유형으로 생성합니다.
4. 클라이언트 JSON을 내려받습니다.
5. 프로젝트 루트에서 인증 도구를 실행합니다.

```sh
python3 tools/google_oauth.py ~/Downloads/client_secret_....json
```

프로젝트 루트에 `client_secret*.json` 파일이 하나뿐이면 인자를 생략할 수
있습니다.

```sh
python3 tools/google_oauth.py
```

refresh token만 만료되거나 철회됐고 기존 생성 헤더가 남아 있다면 원본 client
JSON 없이 기존 client ID와 secret을 재사용할 수 있습니다.

```sh
python3 tools/google_oauth.py --reuse-existing-client
```

브라우저에서 읽기 권한을 승인하면
`include/google_oauth_secrets.h`가 생성됩니다. 펌웨어는
`calendar.readonly` 범위와 refresh token을 사용합니다. 이 헤더는 빌드할 때
펌웨어에 포함되므로 최초 인증이나 재인증 후에는 반드시 다시 빌드·업로드해야
합니다.

외부 앱이 `Testing` 상태이면 refresh token이 일반적으로 7일 후 만료될 수
있습니다. 개인용으로 계속 사용할 때는 OAuth 게시 상태와 Google 계정의 기존
권한을 확인한 후 토큰을 다시 생성하십시오. Serial에 `invalid_grant`가 기록되거나
화면에 Google 인증이 유효하지 않다는 오류가 표시되면 위 재인증 명령을 실행합니다.

기기는 deep sleep 뒤 새 Calendar client를 만들 때 refresh token으로 access token을
받고, 한 조작 모드 안에서는 이를 재사용합니다. Calendar API가 401을 반환하면
access token을 한 번 더 갱신해 요청을 재시도하지만, 만료·철회된 refresh token이나
권한 오류는 15/30/60분 자동 재시도 대상이 아닙니다.

Refresh token은 기기의 flash에서 추출될 수 있습니다. 기기를 분실하거나
양도할 때는 Google 계정의 연결된 앱에서 권한을 철회해야 합니다.

## 3. 기상청 API

공공데이터포털에서
[`기상청_단기예보 조회서비스`](https://www.data.go.kr/data/15084084/openapi.do)를
활용 신청합니다. 펌웨어는 다음 endpoint를 직접 호출합니다.

```text
https://apis.data.go.kr/1360000/VilageFcstInfoService_2.0/getVilageFcst
```

현재 시각에서 15분의 발표 지연을 고려해 `02, 05, 08, 11, 14, 17, 20,
23시` 중 사용할 수 있는 최신 발표를 선택합니다. 단, 오늘 19~21시의 세 슬롯을
모두 확보해야 하므로 더 늦은 발표가 나온 뒤에도 오늘 저녁 조회는 17시 발표본을
사용합니다. 표시 값은 19·20·21시 샘플의 평균 기온과 최저·최고 기온, 최대
강수확률이며 일 최저·최고 기온이 아닙니다.

과거 날짜는 저장된 예보가 있으면 API를 호출하지 않고 `저장됨`으로 표시합니다.
캐시가 없거나 먼 미래처럼 선택한 발표본에 해당 날짜가 없으면 날씨 없음으로
표시될 수 있습니다. KMA 요청 제한은 25초, 응답 384KiB, 예보 항목 1000건입니다.

## 4. 빌드와 업로드

```sh
pio run -e m5paper
pio run -e m5paper -t upload
pio device monitor -b 115200
```

`pio`가 PATH에 없다면 PlatformIO 기본 가상환경을 직접 사용할 수 있습니다.

```sh
~/.platformio/penv/bin/pio run -e m5paper
```

이 프로젝트는 PlatformIO의 `m5stack-fire` 메모리 프로필을 사용하되,
M5Unified fallback board와 빌드 매크로를 M5Paper로 지정합니다.

## 화면

540x960 세로 화면은 다음 순서로 구성됩니다.

- 선택 날짜와 마지막 브리핑 갱신 시각
- 배터리 백분율, 전압, 마지막 측정 시각
- 선택 날짜의 기상청 날씨
- 선택 날짜의 Google Calendar 일정 최대 9건
- 갱신 시점의 Google News 주요 제목 최대 6건과 수집 시각
- 선택 날짜와 사용자의 띠에 따른 운세

일정은 현재 시각 경과 여부와 관계없이 선택 날짜에 겹치는 항목을 조회합니다.
종일 또는 시작 시각, 제목, URL이 아닌 장소를 표시하며 종료 시각은 표시하지
않습니다. 종일 일정이 먼저 나오고 9건보다 많으면 `외 N건` 또는 집계가 완전하지
않을 때 `외 N건 이상`으로 표시합니다. 전체 조회에서는 선택된 숨김 달력도
포함하되 일정 저장 한도는 256건입니다.

Calendar List와 각 일정 목록은 최대 20페이지까지 읽으며, 전체 Calendar 조회는
90초·64요청 안에서 끝내야 합니다. 먼저 조회한 달력부터 256건 저장 한도를
사용합니다.

뉴스 화면은 제목과 매체명만 표시합니다. 캐시에는 중복 판정과 시각 검증을 위한
GUID와 발행 시각도 저장하지만 기사 본문과 RSS description은 사용하지 않습니다.
상단의 `브리핑 갱신` 시각은 하나 이상의 원격 소스가 정상 응답한 시각이며 모든
소스의 성공을 뜻하지 않습니다. 모두 캐시·설정 오류 결과라면 이전 시각을 유지합니다.

## 휠 조작

- Deep sleep 중 중앙 Click: 배터리와 활성 표시만 갱신하고 15초 조작 모드 진입
- 조작 모드의 Up: 다음 날 전체 브리핑 조회
- 조작 모드의 Down: 전날 전체 브리핑 조회
- 조작 모드의 Click: 선택 날짜를 조회하고 화면을 지운 뒤 clean refresh
- 각 조회·렌더링 완료 후 15초 동안 입력 없음: 활성 표시를 지우고 deep sleep
- 2초 안에 해제되지 않는 버튼이나 GPIO sleep 설정 오류: 조작을 끝내고 sleep

Deep sleep에서는 GPIO38 중앙 버튼만 감시합니다. Up/Down은 조작 모드에서만
GPIO light sleep wake source로 활성화됩니다. 같은 조작 모드에서는 Google
access token과 선택 달력 목록을 RAM에서 재사용하며 deep sleep 뒤에는 유지하지
않습니다.

날짜 이동과 시간 계산은 펌웨어 지원 epoch인 `2024-01-01 00:00:00 UTC`부터
`2037-12-31 23:59:59 UTC` 안에서만 정상 동작하며, 데이터 원천의 범위도
다릅니다.

- Calendar와 운세: 지원 시간 범위 안의 모든 선택 날짜
- 날씨: 현재 단기예보 범위 또는 기기에 남아 있는 날짜별 캐시
- 뉴스: 선택 날짜와 무관하게 갱신 시점의 최신 주요뉴스

오전 6시 자동 갱신은 선택 날짜를 오늘로 되돌립니다.

Up/Down/Click 같은 수동 조회 실패는 새로운 15/30/60분 자동 재시도를 시작하지
않습니다. 또한 Click은 캐시를 삭제하거나 우회하지 않으므로 과거 날씨는 저장된
값을 사용하고, 날씨·뉴스 실시간 조회 실패 시 유효한 캐시로 대체될 수 있습니다.

## 배터리와 저전력

배터리 잔량은 측정 전압을 선형 환산합니다.

```text
3300mV = 0%
3700mV = 50%
4100mV = 100%
```

범위 밖 값은 0~100%로 제한합니다. 매시 00분과 30분의 일반 wake에서는 WiFi와
SNTP를 켜거나 전체 canvas를 만들지 않고 우측 상단의 1-bit 부분 canvas만
갱신합니다. 06시 전체 갱신이나 재시도와 겹치면 전체 화면에 새 배터리 값을
포함해 한 wake에서 처리합니다. 조작 모드가 경계를 지나면 조작 종료 시의 부분
갱신이 그 경계의 배터리 갱신을 대신합니다.

대기 진입 전에는 WiFi, SNTP, 외부 5V 출력과 터치 컨트롤러를 정지합니다.
IMU, 마이크, 스피커와 외부 디스플레이 초기화는 생략합니다. GPIO2 power hold와
중앙 버튼 wake를 유지한 채 deep sleep에 진입합니다.

실제 소비전류를 확인할 때는 USB를 분리해야 합니다.

NTP는 마지막 성공 동기화 후 24시간이 지났을 때 다시 시도합니다. NTP가 실패해도
최근 7일 안에 동기화된 RTC 시각이 있으면 조회를 계속하며, 사용할 수 있는 시각이
없을 때만 자동 재시도 대상으로 처리합니다.

RTC 메모리에는 다음 wake 종류, 재시도 횟수·시각·대상 날짜, 선택 날짜, 마지막
NTP·화면 갱신 시각 같은 제어 상태만 checksum과 version을 붙여 보존합니다.
access token, 일정과 현재 날씨·뉴스 결과, canvas는 RTC 메모리에 보존하지 않지만
LittleFS의 날씨·뉴스 캐시는 deep sleep 뒤에도 남습니다. RTC low-voltage가
감지되면 NTP 신선도와 그날의 자동 갱신 기록을 초기화하고 다음 자동 기회에 복구용
전체 조회를 수행합니다.

## 뉴스 정책

Google News RSS는 안정성이 보장된 공식 개발 API가 아닙니다. 전체 브리핑을
갱신할 때 Top Stories, 국내, 세계, 경제 피드를 조회하고, 중복 출현·피드 순위·
최신성·종합언론 여부를 반영해 최대 6건을 고릅니다. 연예·예능·일반 경기 기사와
클릭베이트 제목은 제외하며, 올림픽·월드컵·아시안게임·국가대표 결승이나 메달처럼
종합언론의 Top Stories에도 오른 대형 스포츠 이슈는 허용합니다.

각 피드에서 최대 40건을 읽고 피드별 상위 24건, 전체 96건을 후보로 사용합니다.
72시간보다 오래됐거나 현재보다 1시간 넘게 미래인 기사는 제외하고, 같은 매체는
최종 2건까지만 허용합니다. RSS 요청별 제한은 25초와 128KiB입니다.

00분과 30분의 배터리 부분 갱신에서는 뉴스를 조회하지 않습니다. 뉴스 조회가
모두 실패하면 수집 시각이 24시간 이내인 최신 캐시만 사용합니다. 일부 피드가
성공하면 새 결과를 표시·저장하고, 실패가 일시적이면 브리핑 재시도 때 전체 소스와
함께 다시 조회합니다. 피드 조회는 성공했지만 필터를 통과한 기사가 없을 때는 이전
캐시 대신 뉴스 없음으로 표시합니다.

## 오류와 캐시

- 사용할 결과나 캐시가 없는 Calendar, 날씨, 뉴스 오류는 해당 구역에 표시됩니다.
- 한 소스가 실패해도 나머지 정보와 운세는 표시됩니다.
- 날씨는 날짜별 JSON, 뉴스는 최신 JSON 하나로 LittleFS에 저장됩니다.
- Calendar 일정은 flash에 저장하지 않으며 운세는 기기에서 매번 생성합니다.
- 임시 파일 작성 후 rename하여 전원 차단 중 손상 가능성을 줄입니다.
- 정상적인 현재 날짜를 기준으로 90일보다 오래된 날씨 파일은 전체 조회 후
  정리합니다. 날씨 로드 자체에는 별도 TTL 검사가 없고 뉴스만 수집 후 24시간을
  엄격히 검증합니다.
- 날씨 캐시는 현재 격자 설정과 대조하지 않으므로 위치를 바꾼 뒤 과거 날짜를
  열면 기존 위치에서 저장한 예보가 남아 있을 수 있습니다.
- LittleFS를 마운트할 수 없으면 API 캐시 전용 파티션을 포맷하고 다시 마운트하므로
  기존 날씨·뉴스 캐시가 지워질 수 있습니다.
- 자동 cold boot·06시 갱신의 WiFi, 사용할 수 없는 NTP, timeout, 429, 5xx 같은
  일시 오류는 실패 시점부터 15/30/60분 후 최대 세 번 재시도합니다.
- 만료·철회된 token, OAuth client·권한, 서비스 키 오류는 자동 반복하지 않습니다.
- 일부 Calendar만 일시적으로 실패해도 성공 일정을 표시하면서 재시도합니다.
- 날씨나 뉴스의 유효한 캐시를 표시했더라도 실시간 조회가 일시 실패했다면
  재시도합니다. 수동 휠 조회는 이 지연 재시도 시퀀스를 만들지 않습니다.
- 매일 06:00 갱신은 이전 retry보다 우선합니다.

### 날씨 서비스 키 만료

날씨 구역에 `기상청 서비스 키가 만료되었습니다`가 표시되거나 Serial에서
`DEADLINE_HAS_EXPIRED_ERROR`가 확인되면 공공데이터포털의 해당 API 활용신청
페이지에서 이용 기간을 갱신한 뒤 `include/secrets.h`의 `KMA_SERVICE_KEY`를
새 `Decoding` 키로 교체해야 합니다. 격자 좌표 오류가 아니라 인증 오류이므로
`WEATHER_NX`, `WEATHER_NY`를 변경해도 해결되지 않습니다.

## 테스트

호스트 순수 로직 테스트와 OAuth 도구 테스트를 실행합니다.

```sh
pio test -e native
python3 -m unittest discover -s tools/tests -v
```

테스트 범위에는 retained-state checksum과 Gregorian 검증, wake 선택, KST·DST
날짜 경계, RFC3339와 Calendar 날짜 projection, 일정 문구·URL 장소 억제와
timeline layout 유틸리티, 기상청 발표시각·항목 요약·gateway 오류, RSS 파싱·
뉴스 필터·캐시 신선도, HTTP/OAuth 오류 분류, 12띠 운세와 배터리 환산이
포함됩니다.

Native 환경은 순수 라이브러리 로직만 빌드하며 production `src/`는 컴파일하지
않습니다. 캐시, renderer, 앱 orchestration, 전원·휠, 실제 HTTP/TLS와 OAuth
브라우저 callback은 자동 테스트 범위 밖입니다.

다음 항목은 실제 M5Paper에서 별도로 확인해야 합니다.

- USB 분리 상태의 deep-sleep 소비전류
- 00/30분 RTC wake와 배터리 부분 갱신 잔상
- GPIO38 deep-sleep wake와 연속 Up/Down 입력
- RTC low-voltage 복구
- 실제 WiFi, TLS, API 장애와 LittleFS 저장 실패
- Calendar·KMA·뉴스의 실제 API 성공 경로와 OAuth 재인증
- 전체 화면 배치, clean refresh, 캐시 자동 포맷과 end-to-end 재시도
