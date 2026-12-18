import sys

Import("env")  # noqa: F821

if sys.platform == "win32":
    env.Append(LIBS=["ws2_32"])  # noqa: F821
