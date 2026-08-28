#!/usr/bin/env python3
"""Obtain a Google Calendar refresh token using Desktop OAuth with PKCE."""

from __future__ import annotations

import argparse
import base64
import hashlib
import http.server
import json
import os
from pathlib import Path
import re
import secrets
import tempfile
import urllib.error
import urllib.parse
import urllib.request
import webbrowser


AUTH_URL = "https://accounts.google.com/o/oauth2/v2/auth"
TOKEN_URL = "https://oauth2.googleapis.com/token"
SCOPE = "https://www.googleapis.com/auth/calendar.readonly"


class CallbackHandler(http.server.BaseHTTPRequestHandler):
    server: "CallbackServer"

    def do_GET(self) -> None:
        query = urllib.parse.parse_qs(urllib.parse.urlparse(self.path).query)
        self.server.oauth_query = query
        success = "code" in query
        message = (
            "Google Calendar 인증이 완료되었습니다. 이 창을 닫아도 됩니다."
            if success
            else "Google Calendar 인증에 실패했습니다. 터미널을 확인하세요."
        )
        body = (
            "<!doctype html><meta charset='utf-8'>"
            f"<title>M5Paper DayBrief</title><h1>{message}</h1>"
        ).encode("utf-8")
        self.send_response(200)
        self.send_header("Content-Type", "text/html; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, _format: str, *args: object) -> None:
        return


class CallbackServer(http.server.HTTPServer):
    oauth_query: dict[str, list[str]] | None = None


def load_client(path: Path) -> tuple[str, str]:
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except json.JSONDecodeError as error:
        raise ValueError(f"OAuth client JSON is invalid: {path}") from error
    if not isinstance(data, dict):
        raise ValueError(
            f"OAuth client JSON must contain a top-level object: {path}"
        )
    installed = data.get("installed")
    if installed is None:
        raise ValueError(
            "OAuth client must be created as a Desktop app; "
            f"the downloaded file has no 'installed' section: {path}"
        )
    if not isinstance(installed, dict):
        raise ValueError(
            f"OAuth client JSON 'installed' section must be an object: {path}"
        )
    client_id = installed.get("client_id")
    if not isinstance(client_id, str) or not client_id:
        raise ValueError(f"OAuth client JSON has no client_id: {path}")
    client_secret = installed.get("client_secret", "")
    if not isinstance(client_secret, str):
        raise ValueError(
            f"OAuth client JSON has an invalid client_secret: {path}"
        )
    return client_id, client_secret


def load_generated_client(path: Path) -> tuple[str, str]:
    try:
        content = path.read_text(encoding="ascii")
    except OSError as error:
        raise ValueError(f"Existing OAuth header cannot be read: {path}") from error

    def read_define(name: str, required: bool = True) -> str:
        match = re.search(rf"^#define {name} (.+)$", content, re.MULTILINE)
        if match is None:
            if required:
                raise ValueError(f"Existing OAuth header has no {name}")
            return ""
        try:
            value = json.loads(match.group(1))
        except json.JSONDecodeError as error:
            raise ValueError(f"Existing OAuth header has invalid {name}") from error
        if not isinstance(value, str) or (required and not value):
            raise ValueError(f"Existing OAuth header has invalid {name}")
        return value

    return read_define("GOOGLE_CLIENT_ID"), read_define(
        "GOOGLE_CLIENT_SECRET", required=False
    )


def resolve_credentials(path: Path | None, project_root: Path) -> Path:
    if path is not None and path.is_file():
        return path

    candidates = sorted(project_root.glob("client_secret*.json"))
    if path is None and len(candidates) == 1:
        return candidates[0]

    requested = str(path) if path is not None else "client_secret*.json"
    candidate_text = ""
    if candidates:
        candidate_text = "\nFound these candidates instead:\n  " + "\n  ".join(
            str(candidate) for candidate in candidates
        )
    raise FileNotFoundError(
        f"OAuth client JSON not found: {requested}\n\n"
        "In Google Cloud Console:\n"
        "  1. Open APIs & Services > Credentials.\n"
        "  2. Create an OAuth client ID with application type 'Desktop app'.\n"
        "  3. Download its JSON file.\n\n"
        "Then pass the downloaded path, for example:\n"
        "  python3 tools/google_oauth.py "
        "~/Downloads/client_secret_123.apps.googleusercontent.com.json"
        f"{candidate_text}"
    )


def exchange_code(
    client_id: str,
    client_secret: str,
    code: str,
    verifier: str,
    redirect_uri: str,
) -> dict[str, object]:
    fields = {
        "client_id": client_id,
        "code": code,
        "code_verifier": verifier,
        "grant_type": "authorization_code",
        "redirect_uri": redirect_uri,
    }
    if client_secret:
        fields["client_secret"] = client_secret
    request = urllib.request.Request(
        TOKEN_URL,
        data=urllib.parse.urlencode(fields).encode("ascii"),
        headers={"Content-Type": "application/x-www-form-urlencoded"},
        method="POST",
    )
    try:
        with urllib.request.urlopen(request, timeout=30) as response:
            return json.load(response)
    except urllib.error.HTTPError as error:
        detail = error.read().decode("utf-8", errors="replace")
        raise RuntimeError(
            f"Token exchange failed: HTTP {error.code}: {detail}"
        ) from error
    except urllib.error.URLError as error:
        raise RuntimeError(f"Token exchange failed: {error.reason}") from error
    except TimeoutError as error:
        raise RuntimeError("Token exchange failed: request timed out") from error
    except json.JSONDecodeError as error:
        raise RuntimeError("Token exchange failed: response was not valid JSON") from error


def c_string(value: str) -> str:
    return json.dumps(value, ensure_ascii=True)


def write_header(
    output: Path, client_id: str, client_secret: str, refresh_token: str
) -> None:
    output.parent.mkdir(parents=True, exist_ok=True)
    content = (
        "#pragma once\n\n"
        "// Generated by tools/google_oauth.py. Do not commit this file.\n"
        f"#define GOOGLE_CLIENT_ID {c_string(client_id)}\n"
        f"#define GOOGLE_CLIENT_SECRET {c_string(client_secret)}\n"
        f"#define GOOGLE_REFRESH_TOKEN {c_string(refresh_token)}\n"
    )
    temporary: Path | None = None
    try:
        with tempfile.NamedTemporaryFile(
            mode="w",
            encoding="ascii",
            dir=output.parent,
            prefix=f".{output.name}.",
            suffix=".tmp",
            delete=False,
        ) as temp_file:
            temporary = Path(temp_file.name)
            temp_file.write(content)
            temp_file.flush()
            os.fsync(temp_file.fileno())
            os.fchmod(temp_file.fileno(), 0o600)
        os.replace(temporary, output)
        temporary = None
        os.chmod(output, 0o600)
    finally:
        if temporary is not None:
            try:
                temporary.unlink()
            except FileNotFoundError:
                pass


def authenticate_client(client_id: str, client_secret: str, output: Path) -> None:
    verifier = secrets.token_urlsafe(64)
    challenge = base64.urlsafe_b64encode(
        hashlib.sha256(verifier.encode("ascii")).digest()
    ).rstrip(b"=").decode("ascii")
    state = secrets.token_urlsafe(32)

    with CallbackServer(("127.0.0.1", 0), CallbackHandler) as server:
        server.timeout = 300
        port = server.server_address[1]
        redirect_uri = f"http://127.0.0.1:{port}/"
        auth_query = urllib.parse.urlencode(
            {
                "access_type": "offline",
                "client_id": client_id,
                "code_challenge": challenge,
                "code_challenge_method": "S256",
                "prompt": "consent",
                "redirect_uri": redirect_uri,
                "response_type": "code",
                "scope": SCOPE,
                "state": state,
            }
        )
        auth_url = f"{AUTH_URL}?{auth_query}"
        print("Opening the Google authorization page in your browser.")
        if not webbrowser.open(auth_url):
            print(auth_url)
        server.handle_request()
        query = server.oauth_query

    if not query:
        raise TimeoutError("OAuth callback timed out after 5 minutes")
    if query.get("state", [None])[0] != state:
        raise RuntimeError("OAuth state mismatch")
    if "error" in query:
        raise RuntimeError(f"Authorization failed: {query['error'][0]}")
    code = query.get("code", [None])[0]
    if not code:
        raise RuntimeError("Authorization code was not returned")

    token = exchange_code(client_id, client_secret, code, verifier, redirect_uri)
    granted_scopes = str(token.get("scope", "")).split()
    if granted_scopes and SCOPE not in granted_scopes:
        raise RuntimeError(
            "Google Calendar read permission was not granted. "
            "Run this tool again and allow the Calendar permission."
        )
    refresh_token = token.get("refresh_token")
    if not isinstance(refresh_token, str) or not refresh_token:
        raise RuntimeError(
            "Refresh token was not returned; revoke access and try again"
        )
    write_header(output, client_id, client_secret, refresh_token)
    print(f"OAuth credentials written to {output}")


def authenticate(credentials: Path, output: Path) -> None:
    authenticate_client(*load_client(credentials), output)


def main() -> None:
    project_root = Path(__file__).resolve().parent.parent
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "credentials",
        type=Path,
        nargs="?",
        help="Google Desktop OAuth client JSON downloaded from Cloud Console",
    )
    parser.add_argument(
        "--output",
        type=Path,
        default=project_root / "include" / "google_oauth_secrets.h",
    )
    parser.add_argument(
        "--reuse-existing-client",
        action="store_true",
        help="reuse the client ID and secret from the existing output header",
    )
    args = parser.parse_args()
    try:
        if args.reuse_existing_client:
            if args.credentials is not None:
                parser.error(
                    "credentials path and --reuse-existing-client cannot be used together"
                )
            authenticate_client(*load_generated_client(args.output), args.output)
        else:
            credentials = resolve_credentials(args.credentials, project_root)
            authenticate(credentials, args.output)
    except (OSError, TimeoutError, RuntimeError, ValueError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
