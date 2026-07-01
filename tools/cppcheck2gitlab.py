import sys
import json
import hashlib
import xml.etree.ElementTree as ET


def get_line_content(file_path, line_no):
    try:
        with open(file_path, 'r', errors='replace') as f:
            for i, line in enumerate(f):
                if i == (line_no - 1):
                    return line.strip()
    except:
        pass
    return ""


def parse_and_conv_cppcheck(xml_file, json_file):
    issues = []
    try:
        tree = ET.parse(xml_file)
        root = tree.getroot()

        for error in root.iter('error'):
            msg = error.get('msg', 'No message')
            sev = error.get('severity', 'style')
            err_id = error.get('id', 'unknown')

            loc = error.find('location')
            if loc is None:
                continue

            path = loc.get('file', '')
            line = loc.get('line', '1')

            gl_sev_map = {
                'error': 'critical',
                'warning':  'major',
                'style': 'minor',
                'performance': 'minor',
                'portability': 'minor',
                'information': 'info'
            }
            gl_sev = gl_sev_map.get(sev, 'info')

            code = get_line_content(path, int(line))
            unique_str = f"{err_id}:{path}:{msg}:{code}"
            fprint = hashlib.md5(unique_str.encode()).hexdigest()

            issues.append({
                "description": f"[cppcheck] {msg} ({err_id})",
                "check_name": "cppcheck",
                "fingerprint": fprint,
                "severity": gl_sev,
                "location": {
                    "path": path,
                    "lines": {"begin": int(line)}
                },
                "dbg_org_severity": sev,
                "dbg_code_content": code,
                "dbg_uniq": unique_str
            }
            )
        with open(json_file, 'w') as f:
            json.dump(issues, f, indent=2)
    except Exception as e:
        print(f"Error parsing XML: {e}", file=sys.stderr)
        with open(json_file, 'w') as f:
            json.dump([], f)


if __name__ == "__main__":
    if len(sys.argv) < 3:
        print("Usage: python cppcheck2gitlab.py <infile> <outfile>")
        sys.exit(1)
    parse_and_conv_cppcheck(sys.argv[1], sys.argv[2])
