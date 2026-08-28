# Tests

호스트 단위 테스트는 M5Paper 없이 실행할 수 있는 순수 정책만 검증합니다.

```sh
pio test -e native
```

현재 native suite는 다음 순수 로직을 확인합니다.

- `test_app_schedule`: periodic/retry wake와 15/30/60분 재시도
- `test_app_state`: RTC 보존 checksum, 범위 검증, 일일 갱신 상태
- `test_local_time`: KST 날짜 경계, 00/30분 wake, 월말·윤일·DST
- `test_rfc3339`: UTC, offset, 소수초와 잘못된 입력
- `test_event_projection`: 요청 날짜 클리핑과 `[start, end)` 경계
- `test_event_text`: 일정 장소 한 줄 정리 및 URL 장소 숨김
- `test_timeline_layout`: 표시 범위, 최소 높이와 겹침 lane
- `test_api_error_policy`: HTTP/OAuth 오류의 재시도 의미
- `test_battery_level`: 전압 기반 잔량 계산과 범위 제한
- `test_weather_projection`: KMA 발표시각 선택, 날짜 이월, 19~21시 날씨 집계
- `test_news_rss`: RSS fixture, KST 날짜, 엔티티, 중복 및 개수 제한
- `test_fortune_core`: 12띠 계산과 날짜별 문구의 결정성

OAuth PC 도구는 표준 Python unittest로 검증합니다.

```sh
python3 -m unittest discover -s tools/tests -v
```

M5GFX 화면 파형, GPIO wake, 실제 소비전류는 하드웨어 의존성이 있으므로 기기에서
검증해야 합니다.
