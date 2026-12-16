"""Check the selected CMSIS-NN inputs before compiling the Native recipe."""

import hashlib
import json
from pathlib import Path
import sys

from googletest_lock import ROOT, git, regular, unique


FILES = {
    'Include/Internal/arm_nn_compiler.h', 'Include/arm_nn_math_types.h',
    'Include/arm_nn_tables.h', 'Include/arm_nn_types.h',
    'Include/arm_nnfunctions.h', 'Include/arm_nnsupportfunctions.h', 'LICENSE',
    'Source/FullyConnectedFunctions/arm_fully_connected_s8.c',
    'Source/NNSupportFunctions/arm_nn_vec_mat_mult_t_s8.c',
}


def verify(root=ROOT):
    lock_path = regular(root / 'dependencies/cmsis-nn.lock.json')
    lock = json.loads(lock_path.read_text(), object_pairs_hook=unique)
    path = 'external/cmsis-nn'
    source = root / path
    origin = 'https://github.com/X-Gen-Lab/CMSIS-NN.git'
    modules = regular(root / '.gitmodules')
    section = 'submodule.' + path
    fields = {'schema_version', 'kind', 'identifier', 'path', 'upstream_url',
              'fetch_url', 'commit', 'tree', 'license', 'files'}
    if (not isinstance(lock, dict) or set(lock) != fields or
            type(lock['schema_version']) is not int or lock['schema_version'] != 1 or
            lock['kind'] != 'example-inference-source' or lock['identifier'] != 'cmsis_nn' or
            lock['path'] != path or lock['fetch_url'] != origin or
            lock['upstream_url'] != 'https://github.com/ARM-software/CMSIS-NN.git' or
            lock['license'] != {'path': 'LICENSE', 'expression': 'Apache-2.0'} or
            not isinstance(lock['files'], dict) or set(lock['files']) != FILES or
            git(root, 'config', '-f', str(modules), '--get-all', section + '.url') != origin or
            git(root, 'config', '-f', str(modules), '--get-all', section + '.path') != path):
        raise ValueError('CMSIS-NN source or notice differs from its declaration')
    if git(root, 'ls-files', '--stage', '--', path, parent_index=True) != (
            '160000 ' + lock['commit'] + ' 0\t' + path):
        raise ValueError('CMSIS-NN gitlink differs from the reviewed commit')
    if (source.resolve() != source or
            Path(git(source, 'rev-parse', '--show-toplevel')) != source or
            git(source, 'config', '--get-all', 'remote.origin.url') != origin or
            git(source, 'rev-parse', '--symbolic-full-name', 'HEAD') != 'HEAD' or
            git(source, 'rev-parse', 'HEAD') != lock['commit'] or
            git(source, 'rev-parse', 'HEAD^{tree}') != lock['tree'] or
            git(source, 'status', '--porcelain', '--untracked-files=all')):
        raise ValueError('Initialize the clean, pinned CMSIS-NN checkout')
    metadata = Path(git(source, 'rev-parse', '--absolute-git-dir'))
    inputs = [lock_path, modules, Path(__file__), metadata / 'HEAD',
              metadata / 'config', metadata / 'index']
    for name, expected in lock['files'].items():
        member = source / name
        if hashlib.sha256(regular(member).read_bytes()).hexdigest() != expected:
            raise ValueError('CMSIS-NN input differs from lock: ' + name)
        inputs.append(member)
    return [regular(entry) for entry in inputs]


if __name__ == '__main__':
    try:
        print(';'.join(map(str, verify())))
    except (OSError, ValueError, KeyError, TypeError) as error:
        sys.exit('Inference dependency rejected: ' + str(error))
