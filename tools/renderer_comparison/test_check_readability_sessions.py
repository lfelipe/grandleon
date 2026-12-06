# SPDX-License-Identifier: MIT
import json
from pathlib import Path
import shutil
import subprocess
from tempfile import TemporaryDirectory
import unittest
from zipfile import ZipFile

from check_readability_sessions import SCHEMA, summarize


class ReadabilitySessionTest(unittest.TestCase):
    @unittest.skipUnless(shutil.which("ffmpeg") and shutil.which("ffprobe"), "FFmpeg and ffprobe are needed")
    def test_impact_mark_must_fit_the_archived_clip(self):
        with TemporaryDirectory() as directory:
            root = Path(directory)
            clip = root / "clip.mp4"
            subprocess.run([
                "ffmpeg", "-nostdin", "-v", "error", "-f", "lavfi", "-i", "color=s=32x24:r=60",
                "-frames:v", "1", "-c:v", "mpeg4", "-movflags", "+faststart", str(clip),
            ], check=True)
            capture = {"file": "media/clip.mp4", "dimensions": [32, 24]}
            kit = root / "observer.zip"
            index = {"schema": SCHEMA, "platforms": {"playstation": {"motion": {
                "greywater": {"full": capture}, "deepwood": {"reduced": capture},
            }}}}
            with ZipFile(kit, "w") as archive:
                archive.writestr("captures.js", f"const study = {json.dumps(index)};")
                archive.write(clip, capture["file"])

            session = {
                "schema": SCHEMA, "participant": "test", "display": "test", "study": "motion",
                "platform": "playstation", "group": "0", "responses": [],
            }
            for layout, condition, marks in (("greywater", "full", [17]), ("deepwood", "reduced", [])):
                session["responses"].append({
                    "layout": layout, "condition": condition, "capture": capture,
                    "presentation": {"viewport": [32, 24], "device_pixel_ratio": 1,
                                     "duration_ms": 300, "marks_ms": marks},
                    "answers": {"strike": "", "counter": "", "visual_notes": "", "confidence": "low"},
                })
            path = root / "result.json"
            path.write_text(json.dumps(session), encoding="utf-8")
            self.assertEqual(summarize(kit, [path])["sessions"], [session])

            session["responses"][0]["presentation"]["marks_ms"] = [18]
            path.write_text(json.dumps(session), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "impact mark falls after the end"):
                summarize(kit, [path])


if __name__ == "__main__":
    unittest.main()
