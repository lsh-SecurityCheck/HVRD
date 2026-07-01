import sys
import re
import json
import hashlib
import os


def get_line_content(file_path, line_no):
    try:
        with open(file_path, 'r', errors='replace') as f:
            for i, line in enumerate(f):
                if i == (line_no - 1):
                    return line.strip()
    except:
        pass
    return ""


def parse_and_conv_warnings(log, json_file, checker):
    issues = []
    reg = re.compile(r"^([^:]+):(\d+):(\d+):\s?([^:]+): (.+)$")

    try:
        with open(log) as f:
            for l in f:
                m = reg.match(l.strip())
                if not m:
                    continue

                abs_path, line, _, sev, msg = m.groups()
                path = os.path.relpath(abs_path, os.getcwd())

                gl_sev_map = {
                    'error': 'critical',
                    'warning':  'major',
                }
                gl_sev = gl_sev_map.get(sev, 'info')

                code = get_line_content(path, int(line))
                unique_str = f"{path}:{sev}:{msg}:{code}"
                fprint = hashlib.md5(unique_str.encode()).hexdigest()

                issues.append({
                    "description": f"[{checker}] {msg}",
                    "check_name": checker,
                    "fingerprint": fprint,
                    "severity": gl_sev,
                    "location": {
                        "path": path,
                        "lines": {"begin": int(line)}
                    },
                    "dbg_org_severity": sev,
                    "dbg_code_content": code,
                    "dbg_uniq": unique_str
                })

        with open(json_file, 'w') as f:
            json.dump(issues, f, indent=2)
    except Exception as e:
        print(f"Error parsing gcc or sparse log: {e}", file=sys.stderr)
        with open(json_file, 'w') as f:
            json.dump([], f)


if __name__ == "__main__":
    if len(sys.argv) < 4:
        print(
            "Usage: python gccsparse2gitlab.py [sparse|gcc] <infile> <outfile>")
        sys.exit(1)
    parse_and_conv_warnings(sys.argv[2], sys.argv[3], sys.argv[1])
