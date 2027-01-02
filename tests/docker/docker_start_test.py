"""DOCKER-START: the Docker desktop accepts browser connections only from the page the server delivers. Needs no
container and no websockify: websockify's exception class, the child processes and /tmp are stand-ins.
Run: python3 -I tests/docker/docker_start_test.py <checkout>"""
import contextlib
import email.message
import io
import os
import pathlib
import runpy
import signal
import subprocess
import sys
import tempfile
import types
import unittest
from unittest import mock

ROOT = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else pathlib.Path(__file__).resolve().parents[2]).resolve()
DOCKER = ROOT / "docker"
PROXY = "https://photos.example.com"


class AuthenticationError(Exception):
    """The parts of websockify 0.10's class that the plugin uses."""
    def __init__(self, log_msg=None, response_code=403, response_headers={}, response_msg=None):
        self.code, self.msg = response_code, response_msg
        super().__init__("%s %s" % (response_code, log_msg))


def plugin_class(name):
    """What websockify's --auth-plugin=<module>.<class> finds in docker/."""
    module, cls = name.rsplit(".", 1)
    return runpy.run_path(str(DOCKER / f"{module}.py"))[cls]


class Child:
    """A process that runs until every child is up, then the browser proxy ends, and with it start.py."""
    def __init__(self, arguments, code):
        self.args, self.code = arguments, code

    def poll(self):
        return self.code

    def wait(self, timeout=None):
        return 0

    def terminate(self):
        self.code = 0


def run_start(**settings):
    """Run docker/start.py; returns the (arguments, options) of every child it launched, and its error output."""
    launched, real_path = [], pathlib.Path
    with tempfile.TemporaryDirectory() as folder:
        scratch = real_path(folder)
        (scratch / "tmp" / ".X11-unix").mkdir(parents=True)
        (scratch / "password").write_text("example1")

        def path(value):
            ours = str(value).startswith(("/tmp/glancelot-runtime", "/tmp/.X"))
            return scratch / str(value).lstrip("/") if ours else real_path(value)

        def popen(arguments, **options):
            launched.append((arguments, options))
            if arguments[0] == "Xtigervnc":
                (scratch / "tmp" / ".X11-unix" / "X0").touch()
            return Child(arguments, 0 if arguments[0] == "websockify" else None)

        environment = {"VNC_PASSWORD_FILE": str(scratch / "password"), **settings}
        errors = io.StringIO()
        with mock.patch.dict(os.environ, environment), mock.patch.object(pathlib, "Path", path), \
                mock.patch.object(subprocess, "Popen", popen), mock.patch.object(signal, "signal"), \
                mock.patch.object(subprocess, "run", lambda *a, **k: types.SimpleNamespace(stdout=b"")), \
                mock.patch.object(sys, "path", [str(DOCKER), *sys.path]), \
                contextlib.redirect_stderr(errors), contextlib.suppress(SystemExit):
            runpy.run_path(str(DOCKER / "start.py"), run_name="__main__")
    return launched, errors.getvalue()


def refusal(origin, host, allowed=""):
    """None when the desktop, started with these allowed addresses, accepts the connection; else the exception.
    origin and host are one header, a list of several, or None for no such header."""
    launched, errors = run_start(GLANCELOT_ALLOWED_ORIGINS=allowed)
    commands = [arguments for arguments, _ in launched if arguments[0] == "websockify"]
    assert len(commands) == 1, errors
    options = dict(a.split("=", 1) for a in commands[0] if a.startswith("--"))
    if "--auth-plugin" not in options:
        return None
    headers = email.message.Message()
    for name, values in (("Origin", origin), ("Host", host)):
        for value in [values] if isinstance(values, str) else values or []:
            headers[name] = value
    try:
        plugin_class(options["--auth-plugin"])(options.get("--auth-source")).authenticate(headers, "127.0.0.1", 5900)
    except AuthenticationError as error:
        return error
    return None


class BrowserConnections(unittest.TestCase):
    def check(self, accepted, cases):
        for case in cases:
            with self.subTest(case=case):
                self.assertEqual(refusal(*case) is None, accepted)

    def test_page_on_this_machine_connects(self):
        self.check(True, [
            ("http://127.0.0.1:6080", "127.0.0.1:6080"),
            ("http://localhost:6080", "localhost:6080"),
            ("http://localhost:7001", "localhost:7001"),  # GLANCELOT_PORT
            ("http://localhost", "localhost"),
            ("http://127.0.0.1:6080", "127.0.0.1:6080", PROXY),
        ])

    def test_page_behind_a_proxy_connects(self):
        self.check(True, [
            (PROXY, "photos.example.com", PROXY),
            (PROXY, "127.0.0.1:6080", PROXY),  # a proxy that rewrites Host
            (PROXY, "photos.example.com", "HTTPS://Photos.Example.com:443/"),
            ("https://photos.example.com:8443", "photos.example.com:8443", "https://photos.example.com:8443"),
            ("http://192.168.1.5:6080", "192.168.1.5:6080", f"{PROXY}, http://192.168.1.5:6080"),
        ])

    def test_other_pages_are_refused(self):
        self.check(False, [
            ("https://other.example", "127.0.0.1:6080"),
            ("http://localhost:3000", "localhost:6080"),
            ("http://localhost:6080", "127.0.0.1:6080"),
            ("https://localhost:6080", "localhost:6080"),
            ("http://127.0.0.1:6080.other.example", "127.0.0.1:6080"),
            ("null", "127.0.0.1:6080"),
            ("", "127.0.0.1:6080"),
            (None, "127.0.0.1:6080"),
            (["http://127.0.0.1:6080", "https://other.example"], "127.0.0.1:6080"),
            (PROXY, "photos.example.com"),  # not set
            ("http://photos.example.com", "photos.example.com", PROXY),
            ("https://photos.example.com:8443", "photos.example.com", PROXY),
            ("https://photos.example.com.other.example", "127.0.0.1:6080", PROXY),
        ])

    def test_other_server_names_are_refused(self):
        self.check(False, [
            ("http://other.example:6080", "other.example:6080"),
            ("http://localhost.other.example:6080", "localhost.other.example:6080"),
            ("http://127.0.0.1:6080", None),
            ("http://127.0.0.1:6080", ["127.0.0.1:6080", "other.example"]),
            ("http://127.0.0.1:6080@other.example", "127.0.0.1:6080@other.example"),
            ("http://other.example:6080", "other.example:6080", PROXY),
            (PROXY, "other.example:6080", PROXY),
        ])

    def test_refusal_names_the_page_and_the_setting(self):
        error = refusal("https://other.example\nforged line", "127.0.0.1:6080")
        self.assertIsNotNone(error)
        self.assertEqual(error.code, 403)
        self.assertNotIn("other.example", error.msg)
        self.assertIn("https://other.example", str(error))
        self.assertIn("GLANCELOT_ALLOWED_ORIGINS", str(error))
        self.assertNotIn("\n", str(error))

    def test_refusal_of_an_allowed_page_names_the_proxy_host(self):
        for host in ("glancelot", None, ["127.0.0.1:6080", "glancelot"]):
            with self.subTest(host=host):
                message = str(refusal(PROXY, host, PROXY))
                self.assertIn("the proxy must pass on the Host that the browser sent, or send 127.0.0.1", message)
                self.assertNotIn("GLANCELOT_ALLOWED_ORIGINS", message)


class Start(unittest.TestCase):
    def test_websockify_gets_the_check_and_finds_it(self):
        launched, errors = run_start(GLANCELOT_ALLOWED_ORIGINS=f"{PROXY}/")
        self.assertEqual([arguments[0] for arguments, _ in launched],
                         ["Xtigervnc", "openbox", "/opt/glancelot/glancelot", "websockify"], errors)
        arguments, options = launched[-1]
        self.assertEqual(arguments, ["websockify", "--web=/usr/share/novnc",
                                     "--auth-plugin=browser_origin.BrowserOrigin", f"--auth-source={PROXY}",
                                     "6080", "127.0.0.1:5900"])
        self.assertEqual(pathlib.Path(options["env"]["PYTHONPATH"]), DOCKER)

    def test_unusable_setting_stops_the_start_with_a_reason(self):
        for value in ("photos.example.com", "*", "https://*.example.com", "https://photos.example.com/glancelot", "null"):
            with self.subTest(value=value):
                launched, errors = run_start(GLANCELOT_ALLOWED_ORIGINS=value)
                self.assertEqual(launched, [])
                self.assertIn("GLANCELOT_ALLOWED_ORIGINS must hold addresses such as", errors)

    def test_unusable_setting_is_not_repeated(self):
        launched, errors = run_start(GLANCELOT_ALLOWED_ORIGINS=f"{PROXY} https://someone:exam,ple@photos.example.com")
        self.assertEqual(launched, [])
        self.assertIn("entry 2 is not one", errors)
        for typed in ("someone", "exam,", "ple@"):
            self.assertNotIn(typed, errors)

    def test_image_and_compose_carry_the_check(self):
        self.assertRegex((ROOT / "Dockerfile").read_text(encoding="utf-8"),
                         r"(?m)^COPY .*docker/browser_origin\.py .*/opt/glancelot/$")
        self.assertIn("      GLANCELOT_ALLOWED_ORIGINS: ${GLANCELOT_ALLOWED_ORIGINS:-}\n",
                      (ROOT / "compose.yaml").read_text(encoding="utf-8"))


if __name__ == "__main__":
    sys.dont_write_bytecode = True
    stand_in = types.ModuleType("websockify.auth_plugins")
    stand_in.AuthenticationError = AuthenticationError
    sys.modules.update({"websockify": types.ModuleType("websockify"), "websockify.auth_plugins": stand_in})
    unittest.main(argv=sys.argv[:1], verbosity=2)
