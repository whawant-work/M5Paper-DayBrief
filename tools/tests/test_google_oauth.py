import io
import json
import os
from pathlib import Path
import stat
import tempfile
import unittest
from unittest import mock
import urllib.error

from tools import google_oauth


class LoadClientTests(unittest.TestCase):
    def write_json(self, directory: Path, value: object) -> Path:
        path = directory / "oauth-client.json"
        path.write_text(json.dumps(value), encoding="utf-8")
        return path

    def test_loads_installed_client(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            path = self.write_json(
                Path(temporary),
                {"installed": {"client_id": "client-id", "client_secret": "secret"}},
            )

            self.assertEqual(google_oauth.load_client(path), ("client-id", "secret"))

    def test_rejects_damaged_json(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "oauth-client.json"
            path.write_text("{not json", encoding="utf-8")

            with self.assertRaisesRegex(ValueError, "JSON is invalid"):
                google_oauth.load_client(path)

    def test_rejects_non_object_top_level(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            path = self.write_json(Path(temporary), [])

            with self.assertRaisesRegex(ValueError, "top-level object"):
                google_oauth.load_client(path)

    def test_rejects_non_object_installed_section(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            path = self.write_json(Path(temporary), {"installed": "desktop"})

            with self.assertRaisesRegex(ValueError, "'installed'.*object"):
                google_oauth.load_client(path)

    def test_rejects_missing_client_id(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            path = self.write_json(Path(temporary), {"installed": {}})

            with self.assertRaisesRegex(ValueError, "no client_id"):
                google_oauth.load_client(path)


class LoadGeneratedClientTests(unittest.TestCase):
    def test_loads_generated_header(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "oauth.h"
            path.write_text(
                '#define GOOGLE_CLIENT_ID "client\\\"id"\n'
                '#define GOOGLE_CLIENT_SECRET "secret"\n'
                '#define GOOGLE_REFRESH_TOKEN "ignored"\n',
                encoding="ascii",
            )

            self.assertEqual(
                google_oauth.load_generated_client(path), ('client"id', "secret")
            )

    def test_allows_empty_client_secret(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "oauth.h"
            path.write_text(
                '#define GOOGLE_CLIENT_ID "client"\n'
                '#define GOOGLE_CLIENT_SECRET ""\n',
                encoding="ascii",
            )

            self.assertEqual(
                google_oauth.load_generated_client(path), ("client", "")
            )

    def test_rejects_missing_or_invalid_client_id(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "oauth.h"
            path.write_text(
                '#define GOOGLE_CLIENT_SECRET "secret"\n', encoding="ascii"
            )
            with self.assertRaisesRegex(ValueError, "no GOOGLE_CLIENT_ID"):
                google_oauth.load_generated_client(path)

            path.write_text(
                '#define GOOGLE_CLIENT_ID not-a-string\n'
                '#define GOOGLE_CLIENT_SECRET "secret"\n',
                encoding="ascii",
            )
            with self.assertRaisesRegex(ValueError, "invalid GOOGLE_CLIENT_ID"):
                google_oauth.load_generated_client(path)


class ResolveCredentialsTests(unittest.TestCase):
    def test_no_candidates_raises(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            with self.assertRaises(FileNotFoundError):
                google_oauth.resolve_credentials(None, Path(temporary))

    def test_one_candidate_is_selected(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            candidate = Path(temporary) / "client_secret_test.json"
            candidate.touch()

            self.assertEqual(
                google_oauth.resolve_credentials(None, Path(temporary)), candidate
            )

    def test_multiple_candidates_raise(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / "client_secret_a.json").touch()
            (root / "client_secret_b.json").touch()

            with self.assertRaisesRegex(FileNotFoundError, "Found these candidates"):
                google_oauth.resolve_credentials(None, root)

    def test_explicit_existing_path_is_selected(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            explicit = root / "explicit-oauth.json"
            explicit.touch()

            self.assertEqual(google_oauth.resolve_credentials(explicit, root), explicit)


class CStringTests(unittest.TestCase):
    def test_escapes_for_c_string_literal(self) -> None:
        self.assertEqual(
            google_oauth.c_string('quote " newline\n snowman \u2603'),
            '"quote \\" newline\\n snowman \\u2603"',
        )


class ExchangeCodeTests(unittest.TestCase):
    def exchange(self) -> dict[str, object]:
        return google_oauth.exchange_code(
            "client-id", "secret", "code", "verifier", "http://localhost/"
        )

    @mock.patch("tools.google_oauth.urllib.request.urlopen")
    def test_returns_token_response(self, urlopen: mock.Mock) -> None:
        urlopen.return_value = io.BytesIO(b'{"refresh_token": "refresh"}')

        self.assertEqual(self.exchange(), {"refresh_token": "refresh"})
        request = urlopen.call_args.args[0]
        self.assertEqual(request.get_method(), "POST")
        self.assertIn(b"client_secret=secret", request.data)
        urlopen.assert_called_once_with(request, timeout=30)

    @mock.patch("tools.google_oauth.urllib.request.urlopen")
    def test_http_error_becomes_runtime_error(self, urlopen: mock.Mock) -> None:
        urlopen.side_effect = urllib.error.HTTPError(
            google_oauth.TOKEN_URL,
            400,
            "Bad Request",
            {},
            io.BytesIO(b'{"error":"invalid_grant"}'),
        )

        with self.assertRaisesRegex(RuntimeError, "HTTP 400.*invalid_grant"):
            self.exchange()

    @mock.patch("tools.google_oauth.urllib.request.urlopen")
    def test_url_error_becomes_runtime_error(self, urlopen: mock.Mock) -> None:
        urlopen.side_effect = urllib.error.URLError("network unavailable")

        with self.assertRaisesRegex(RuntimeError, "network unavailable"):
            self.exchange()

    @mock.patch("tools.google_oauth.urllib.request.urlopen")
    def test_timeout_becomes_runtime_error(self, urlopen: mock.Mock) -> None:
        urlopen.side_effect = TimeoutError("timed out")

        with self.assertRaisesRegex(RuntimeError, "request timed out"):
            self.exchange()

    @mock.patch("tools.google_oauth.urllib.request.urlopen")
    def test_invalid_json_becomes_runtime_error(self, urlopen: mock.Mock) -> None:
        urlopen.return_value = io.BytesIO(b"not json")

        with self.assertRaisesRegex(RuntimeError, "not valid JSON"):
            self.exchange()


class WriteHeaderTests(unittest.TestCase):
    def test_writes_expected_content_with_private_permissions(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary) / "generated" / "oauth.h"

            google_oauth.write_header(output, 'client"id', "secret", "refresh")

            self.assertEqual(
                output.read_text(encoding="ascii"),
                "#pragma once\n\n"
                "// Generated by tools/google_oauth.py. Do not commit this file.\n"
                '#define GOOGLE_CLIENT_ID "client\\\"id"\n'
                '#define GOOGLE_CLIENT_SECRET "secret"\n'
                '#define GOOGLE_REFRESH_TOKEN "refresh"\n',
            )
            self.assertEqual(stat.S_IMODE(output.stat().st_mode), 0o600)

    def test_atomically_replaces_existing_file_from_same_directory(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary) / "oauth.h"
            output.write_text("old content", encoding="ascii")
            real_replace = os.replace
            observed: dict[str, object] = {}

            def inspect_replace(source: Path, destination: Path) -> None:
                source_path = Path(source)
                observed["same_directory"] = source_path.parent == output.parent
                observed["old_content"] = output.read_text(encoding="ascii")
                observed["temporary_mode"] = stat.S_IMODE(source_path.stat().st_mode)
                observed["destination"] = Path(destination)
                real_replace(source, destination)

            with mock.patch(
                "tools.google_oauth.os.replace", side_effect=inspect_replace
            ) as replace:
                google_oauth.write_header(output, "client", "secret", "refresh")

            replace.assert_called_once()
            self.assertEqual(
                observed,
                {
                    "same_directory": True,
                    "old_content": "old content",
                    "temporary_mode": 0o600,
                    "destination": output,
                },
            )
            self.assertIn("GOOGLE_REFRESH_TOKEN", output.read_text(encoding="ascii"))

    def test_removes_temporary_file_when_replacement_fails(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            output = root / "oauth.h"
            output.write_text("old content", encoding="ascii")

            with mock.patch(
                "tools.google_oauth.os.replace", side_effect=OSError("replace failed")
            ):
                with self.assertRaisesRegex(OSError, "replace failed"):
                    google_oauth.write_header(output, "client", "secret", "refresh")

            self.assertEqual(output.read_text(encoding="ascii"), "old content")
            self.assertEqual(list(root.iterdir()), [output])


if __name__ == "__main__":
    unittest.main()
