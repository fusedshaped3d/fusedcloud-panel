# PlatformIO pre-script: don't build LVGL's ARM assembly (helium / neon) files - they are for ARM chips,
# and on ESP-IDF 5 their includes break the Xtensa assembler.
Import("env")


def skip_arm_asm(node):
    p = node.get_path().replace("\\", "/")
    if "/lvgl/" in p and ("/helium/" in p or "/neon/" in p):
        return None
    return node


env.AddBuildMiddleware(skip_arm_asm, "*.S")
