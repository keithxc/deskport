#!/usr/bin/env python3
"""Verify the Vulkan DMA-BUF layout overlay applies cleanly to both Linux host tarballs."""

# Guard direct test/build entrypoints before local imports or output creation.
import sys as _storage_sys
_storage_sys.dont_write_bytecode = True
_storage_sys.path.insert(0, str(__import__('pathlib').Path(__file__).resolve().parents[1] / 'scripts'))
import build_storage as _build_storage
if __name__ == '__main__':
    _build_storage.bootstrap()

from pathlib import Path
import subprocess
import sys
import tarfile
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
OVERLAY = ROOT / 'host/overlays/patch-host-vulkan-dmabuf-layout.py'


class VulkanDmabufLayoutOverlayTest(unittest.TestCase):
    def check_tarball(self, archive: Path, member: str):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            target = root / 'src/platform/linux/vulkan_encode.cpp'
            target.parent.mkdir(parents=True, exist_ok=True)
            with tarfile.open(archive) as tf:
                target.write_bytes(tf.extractfile(member).read())

            subprocess.run([sys.executable, str(OVERLAY), str(root)], check=True)
            patched = target.read_text()
            self.assertIn('bool acquired = false;', patched)
            self.assertIn('if (!src.acquired) {', patched)
            self.assertIn('src_barrier.oldLayout = VK_IMAGE_LAYOUT_GENERAL;', patched)
            self.assertIn('src.acquired = true;', patched)
            self.assertNotIn('src_barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;', patched)
            # Destination target barrier still starts from UNDEFINED on first frame.
            self.assertIn('dst_barriers[i].oldLayout = target.initialized ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_UNDEFINED;', patched)

            # Second run must be a no-op (idempotent).
            subprocess.run([sys.executable, str(OVERLAY), str(root)], check=True)
            self.assertEqual(target.read_text(), patched)

    def test_linux_nix_tarball(self):
        self.check_tarball(ROOT / 'host/vendor/sunshine-nix.tar.gz', 'sunshine/src/platform/linux/vulkan_encode.cpp')

    def test_linux_portable_tarball(self):
        self.check_tarball(ROOT / 'host/vendor/sunshine.tar.gz', 'src/platform/linux/vulkan_encode.cpp')


if __name__ == '__main__':
    unittest.main()
