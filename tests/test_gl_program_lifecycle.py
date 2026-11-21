"""The GL game program is recreated from the frame when it is missing.

Surface callbacks can arrive out of order when the view is swapped (the new surface is created before the old one
is destroyed), and the destroy callback deletes the program. Without a lazy recreate in the frame the game draws
with program 0 and shows a black screen until the process is restarted. There is no GL context in the test
runner, so this pins the shape of the fix in the native source.
"""
import re
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
JNI = REPO / "app" / "src" / "main" / "cpp" / "tmnt_jni.cpp"


def function_body(source: str, signature: str) -> str:
    start = source.index(signature)
    depth = 0
    for i in range(source.index("{", start), len(source)):
        if source[i] == "{":
            depth += 1
        elif source[i] == "}":
            depth -= 1
            if depth == 0:
                return source[start:i + 1]
    raise AssertionError(f"unterminated body for {signature}")


class GlProgramLifecycleTests(unittest.TestCase):
    def setUp(self):
        self.src = JNI.read_text()

    def test_the_program_is_created_by_one_function(self):
        self.assertEqual(len(re.findall(r"static void createGameProgram\(\)", self.src)), 1)

    def test_surface_creation_creates_the_program_under_the_game_lock(self):
        body = function_body(self.src, "Java_com_tmnt2007_port_MainActivity_nativeGameSurfaceCreated")
        lock = body.index("std::lock_guard<std::mutex> lock(g_gameMutex)")
        self.assertLess(lock, body.index("createGameProgram();"))

    def test_the_frame_recreates_a_missing_program_before_it_draws(self):
        body = function_body(self.src, "Java_com_tmnt2007_port_MainActivity_nativeGameFrame")
        self.assertIn("if (!g_gameProgram) createGameProgram();", body)
        self.assertLess(body.index("if (!g_gameProgram) createGameProgram();"),
                        body.index("glClear(GL_COLOR_BUFFER_BIT"))


if __name__ == "__main__":
    unittest.main()
