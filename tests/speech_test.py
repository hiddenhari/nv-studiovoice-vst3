import base64
import io
from pathlib import Path
import re
import sys
import unittest
import wave
from array import array
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "src"))
import speech


class SpeechTest(unittest.TestCase):
    def test_offset_and_ab(self):
        x = array("f", [0.0]*12000 + [.25]*2000 + [-.1]*9000 + [0.0]*25000)
        y = array("f", [0.0]*3360) + x + array("f", [0.0]*(24000-3360))
        self.assertEqual(speech.estimate(x, y)[0], 3360)
        with TemporaryDirectory() as temp:
            folder = Path(temp)
            speech.comparison(folder, x, y, 3360)
            self.assertEqual(speech.read_pcm(folder/"input.wav"), speech.read_pcm(folder/"output.wav"))
            page = (folder/"compare.html").read_text(encoding="utf8")
            data = base64.b64decode(re.search("base64,([^']+)", page)[1])
            with wave.open(io.BytesIO(data)) as w:
                self.assertEqual((w.getnchannels(), w.getnframes()), (2, len(x)))

    def test_silence(self):
        with self.assertRaises(ValueError):
            speech.estimate([0.0]*48000, [0.0]*72000)


if __name__ == "__main__":
    unittest.main()
