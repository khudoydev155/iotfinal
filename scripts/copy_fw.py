Import("env")
import os
import shutil

if env.subst("$PIOENV") == "wokwi":
    OUT = os.path.join(".pio", "build", "wokwi")
    os.makedirs(OUT, exist_ok=True)

    def _copy_to_wokwi(target, source, env):
        src = str(target[0])
        if not os.path.exists(src):
            print(f"[wokwi] WARN: build artifact not found: {src}")
            return
        dst = os.path.join(OUT, os.path.basename(src))
        if os.path.abspath(src) != os.path.abspath(dst):
            shutil.copy2(src, dst)
            print(f"[wokwi] copied {src} -> {dst}")

    env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", _copy_to_wokwi)
    env.AddPostAction("$BUILD_DIR/${PROGNAME}.elf", _copy_to_wokwi)
