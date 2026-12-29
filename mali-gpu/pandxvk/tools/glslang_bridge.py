import os
import re
import subprocess
import sys

def norm_path(p):
    def repl(m):
        drv = m.group(1).lower()
        rest = m.group(2).replace('\\', '/')
        return f'/mnt/{drv}/{rest}'
    out = re.sub(r'([A-Za-z]):[\\/]([^ \t"\'=]*)', repl, p)
    if not out.startswith('-D') and '\\' in out:
        if out.startswith('-o') and len(out) > 2:
            out = '-o' + out[2:].replace('\\', '/')
        elif out.startswith('-I') and len(out) > 2:
            out = '-I' + out[2:].replace('\\', '/')
        elif not out.startswith('-'):
            out = out.replace('\\', '/')
    return out

def main():
    cwd_wsl = norm_path(os.getcwd())
    args = [norm_path(a) for a in sys.argv[1:]]
    cmd = ['wsl.exe', '-d', 'Ubuntu22.04', '--', 'env', '--chdir=' + cwd_wsl, '/usr/bin/glslangValidator'] + args
    res = subprocess.run(cmd)
    return res.returncode

if __name__ == '__main__':
    sys.exit(main())
