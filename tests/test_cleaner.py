import tempfile
import unittest
from pathlib import Path
from src.cleaner import scan_directory

class ScannerTests(unittest.TestCase):
    def test_counts_and_does_not_modify(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            a, b = root / "one.bin", root / "two.bin"
            a.write_bytes(b"123")
            b.write_bytes(b"12345")
            before = (a.read_bytes(), b.read_bytes())
            count, total, largest = scan_directory(root)
            self.assertEqual(count, 2)
            self.assertEqual(total, 8)
            self.assertEqual(largest[0][0], 5)
            self.assertEqual((a.read_bytes(), b.read_bytes()), before)

    def test_empty_directory(self):
        with tempfile.TemporaryDirectory() as temp:
            self.assertEqual(scan_directory(Path(temp)), (0, 0, []))

if __name__ == "__main__":
    unittest.main()
