"""PlatformIO pre-script for env:host_fcsitl -- link Winsock, on Windows only.

TcpMspPort's Windows half calls socket(), send() and recv() out of ws2_32,
which MinGW does not link by default. The library cannot simply be named in
platformio.ini's build_flags: -lws2_32 on a Linux host fails the link, and the
same env has to build on both (ubuntu-latest and windows-latest each build it
in CI). So the decision is made where the host is known, which is here.

Nothing else belongs in this script. The env's sources, flags and lib_ignore
are platformio.ini's to state.
"""
import sys

Import("env")  # noqa: F821  -- injected by PlatformIO

if sys.platform == "win32":
    env.Append(LIBS=["ws2_32"])  # noqa: F821
