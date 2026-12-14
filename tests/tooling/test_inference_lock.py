"""Check the exact external kernel inputs without changing their checkout."""

import json
from unittest import TestCase
from unittest.mock import patch

import inference_lock as lock


class InferenceInputs(TestCase):
    def setUp(self):
        self.document = json.loads(
            (lock.ROOT / 'dependencies/cmsis-nn.lock.json').read_text())

    def test_actual_checkout_and_both_kernels_are_admitted(self):
        files = lock.verify()
        self.assertTrue(all(path.is_file() for path in files))
        self.assertEqual({path.name for path in files if path.suffix == '.c'},
                         {'arm_fully_connected_s8.c', 'arm_nn_vec_mat_mult_t_s8.c'})
        self.assertIn(lock.ROOT / 'external/cmsis-nn/LICENSE', files)

    def rejected(self, reason):
        with patch.object(lock.json, 'loads', return_value=self.document):
            with self.assertRaisesRegex(ValueError, reason):
                lock.verify()

    def test_missing_header_and_unreviewed_fields_are_rejected(self):
        self.document['unreviewed'] = True
        self.rejected('declaration')
        del self.document['unreviewed']
        del self.document['files']['Include/arm_nnfunctions.h']
        self.rejected('declaration')

    def test_mismatched_gitlink_is_rejected(self):
        self.document['commit'] = '1' * 40
        self.rejected('gitlink')

    def test_modified_license_digest_is_rejected(self):
        self.document['files']['LICENSE'] = '0' * 64
        self.rejected('input differs')
