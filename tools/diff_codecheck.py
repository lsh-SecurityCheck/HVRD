import sys
import json
import os


def load(path):
    if not os.path.exists(path):
        return []
    with open(path) as f:
        return json.load(f)


def main():
    base = load(sys.argv[1])
    new = load(sys.argv[2])

    base_fingers = {i['fingerprint'] for i in base}

    diffs = [i for i in new if i['fingerprint'] not in base_fingers]

    if diffs:
        print(f"xxx {len(diffs)} new issues founds.")
        for i in diffs:
            path = i.get('location', {}).get('path', '?')
            line = i.get('location', {}).get('lines', {}).get('begin', '?')
            print(
                f"  {path}:{line}:{i.get('dbg_org_severity')}:{i.get('description')}")
    else:
        print("No new issues.")


if __name__ == '__main__':
    if len(sys.argv) < 3:
        print("Too few arguments.")
        sys.exit(0)
    main()
