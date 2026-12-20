"""Avoid a throwing heap allocation on every ArduinoOTA and NTP UDP poll."""
from pathlib import Path

Import("env")


def udp_buffer(build_env, node):
    # Arduino ESP32 2.0.6. Patch a build-local copy only. Both callers have
    # dedicated task stacks (8 KiB NTP, 12 KiB web). Never share a static buffer.
    source = Path(node.srcnode().get_abspath()).read_text(encoding="utf-8")
    start = source.index("int WiFiUDP::parsePacket()")
    end = source.index("int WiFiUDP::available()", start)
    body = source[start:end]
    allocation = "char * buf = new char[1460];"
    if body.count(allocation) != 1 or body.count("delete[] buf;") != 2:
        raise RuntimeError("Review UDP buffer override for the selected ESP32 core")
    body = body[:body.index(allocation)] + "char buf[1460];\n  " + body[body.index("if ((len = recvfrom"):]
    body = body.replace("delete[] buf;", "")
    out = Path(build_env.subst("$BUILD_DIR")) / "udp" / "WiFiUdp.cpp"
    out.parent.mkdir(parents=True, exist_ok=True)
    updated = source[:start] + body + source[end:]
    if not out.exists() or out.read_text(encoding="utf-8") != updated:
        out.write_text(updated, encoding="utf-8")
    return build_env.File(str(out))


env.AddBuildMiddleware(udp_buffer, "*WiFiUdp.cpp")
