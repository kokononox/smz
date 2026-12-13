"""Host only: experimental Guard and synthetic scenes."""
import pathlib, subprocess, tempfile, unittest
ROOT=pathlib.Path(__file__).resolve().parents[3]
class MisleadingScenes(unittest.TestCase):
 def test_guard(self):
  with tempfile.TemporaryDirectory() as tmp:
   binary=pathlib.Path(tmp)/"test"
   subprocess.run(["cc","-std=c11","-Wall","-Wextra","-Werror","-DABVM_ALPHA_MODE=1","-DABVM_ALPHA_JOINT_EXPERIMENT=1", "-I"+str(ROOT/"firmware/abvm/include"),"-I"+str(ROOT/"firmware/abvm/pico"),str(ROOT/"firmware/abvm/pico/guard_runtime.c"),str(ROOT/"firmware/abvm/tests/alpha_joint_misleading_guard_smoke.c"),"-o",str(binary)],check=True)
   subprocess.run([str(binary)],check=True)
if __name__=="__main__": unittest.main()
