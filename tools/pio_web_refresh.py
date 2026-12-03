# PlatformIO pre-build hook (esp32s3 env): force a CMake reconfigure when web/ or the settings file is newer
# than the last configure, so the embedded settings/setup pages are never stale. PlatformIO reuses its cached
# CMake reply and ignores CMAKE_CONFIGURE_DEPENDS (src/CMakeLists.txt embeds web/ files at configure time).
import glob
import os
import shutil

Import("env")  # noqa: F821  (provided by PlatformIO/SCons)

project = env.subst("$PROJECT_DIR")
reply = os.path.join(env.subst("$BUILD_DIR"), ".cmake", "api", "v1", "reply")
inputs = glob.glob(os.path.join(project, "web", "*"))
conf = os.environ.get("DECKHAND_CONF", "")
if conf:
    inputs.append(conf)

if os.path.isdir(reply) and inputs:
    newest_input = max(os.path.getmtime(p) for p in inputs if os.path.isfile(p))
    if newest_input > os.path.getmtime(reply):
        print("deckhand: web/ or settings changed since the last configure; reconfiguring")
        shutil.rmtree(reply)
