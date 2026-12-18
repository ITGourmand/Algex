import unittest

import algex


class LibraryVersionTests(unittest.TestCase):
    def test_is_a_dotted_number(self) -> None:
        self.assertRegex(algex.library_version(), r"^\d+\.\d+\.\d+")


if __name__ == "__main__":
    unittest.main()
