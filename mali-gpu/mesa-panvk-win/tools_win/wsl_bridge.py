import os
import re
import subprocess
import sys

def win_to_wsl(p):
    # Handle drive-letter paths inside plain args, -I<path>, -fmacro-prefix-map=<p1>=<p2>, etc.
    def repl(m):
        drv = m.group(1).lower()
        rest = m.group(2).replace('\\', '/')
        return f'/mnt/{drv}/{rest}'
    return re.sub(r'([A-Za-z]):[\\/]([^ \t"\'=]*)', repl, p)

def wsl_to_win(text):
    def repl(m):
        drv = m.group(1).upper()
        rest = m.group(2)
        return f'{drv}:/{rest}'
    return re.sub(r'/mnt/([a-z])/([^ \t\r\n:]*)', repl, text)

def main():
    if len(sys.argv) < 2:
        sys.stderr.write("Usage: wsl_bridge.py <tool> [args...]\n")
        return 2

    tool = sys.argv[1]
    raw_args = sys.argv[2:]
    cwd_wsl = win_to_wsl(os.getcwd())
    tool_wsl = f'/mnt/d/mesa/tools_win/wsl_bin/{tool}'

    depfile_win = None
    wsl_args = []
    i = 0
    while i < len(raw_args):
        a = raw_args[i]
        if a == '--depfile' and i + 1 < len(raw_args):
            depfile_win = raw_args[i + 1]
            wsl_args.append(a)
            wsl_args.append(win_to_wsl(raw_args[i + 1]))
            i += 2
            continue
        wsl_args.append(win_to_wsl(a))
        i += 1

    if tool == 'mesa_clc':
        # Inject WSL clang-15 builtin include dir so opencl-c-base.h is found
        if '--' in wsl_args:
            idx = wsl_args.index('--')
            wsl_args.insert(idx + 1, '-I/usr/lib/llvm-15/lib/clang/15.0.7/include')
        else:
            wsl_args.extend(['--', '-I/usr/lib/llvm-15/lib/clang/15.0.7/include'])

    # Safely run inside matching WSL cwd with /tmp/spirv_prefix/lib on LD_LIBRARY_PATH
    cmd = ['wsl.exe', '-d', 'Ubuntu22.04', '--', 'env',
           'LD_LIBRARY_PATH=/tmp/spirv_prefix/lib:/tmp/spirv_prefix/lib64',
           '--chdir=' + cwd_wsl, tool_wsl] + wsl_args
    res = subprocess.run(cmd)

    if res.returncode == 0 and depfile_win and os.path.exists(depfile_win):
        with open(depfile_win, 'r', encoding='utf-8', errors='replace') as f:
            data = f.read()
        data = wsl_to_win(data)
        with open(depfile_win, 'w', encoding='utf-8') as f:
            f.write(data)

    return res.returncode

if __name__ == '__main__':
    sys.exit(main())
