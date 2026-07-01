import sys
import re
import csv
import enum

cmd_args = sys.argv

class LineType(enum.Enum):
    DEFINE = 1
    STRUCT_START = 2
    STRUCT_MEMBER = 3
    STRUCT_END = 4
    OTHER = 5

class ParseState(enum.Enum):
    NONE = 1        # 
    START = 2       # 構造体の定義名を見つけた状態
    MEMBER = 3      # 構造体のメンバーを見つけた状態

class MemberType(enum.Enum):
    NORMAL = 1   # 配列またはポインタ以外
    ARRAY = 2    # 配列
    POINTER = 3   # ポインタ型

def parseline(line):
    pres = None
    pres = get_define_from_line(line)
    if pres is not None:
        return (LineType.DEFINE, pres)
    pres = get_struct_name_from_line(line)
    if pres is not None:
        return (LineType.STRUCT_START, pres)
    pres = get_struct_definition_end_line(line)
    if pres is not None:
        return (LineType.STRUCT_END, None)
    pres = get_struct_member_from_line(line)
    if pres is not None:
        pres2 = append_struct_member_type(pres)
        return (LineType.STRUCT_MEMBER, pres2)
    return (LineType.OTHER, None)

# lineからdefineの定義を抽出する。
# マクロ関数や、置換後の文字列にスペースが入っている場合は未対応
def get_define_from_line(line):
    res = re.match(r'(?:#define)[\t|\s]+((?:[A-Z]|[a-z]|[0-9]|_)+)[\t|\s]+((?:[A-Z]|[a-z]|[0-9]|_)+)', line)
    # マッチした場合のres.groups()は(「置換前文字列」,「置換後文字列」)
    if res is not None:
        return list(res.groups())
    return None

# lineから構造体定義の構造体名を抽出する。
def get_struct_name_from_line(line):
    res = re.match(r'[\t|\s]*struct[\t|\s]+(hvr_t_(?:[A-Z]|[a-z]|[0-9]|_)+)[\t|\s]*(?!;)', line)
    # マッチした場合のres.groups()は(「構造体名」,)
    if res is not None:
        return list(res.groups())
    return None

# lineから構造体定義の末尾を抽出する。
def get_struct_definition_end_line(line):
    res = re.match(r'(\}[\t|\s]*;)', line)
    if res is not None:
        return list(res.groups())
    return None

# lineから構造体のメンバーの型とメンバ名を抽出する
def get_struct_member_from_line(text):
    res = re.match(r'[\t|\s]*((?:[A-Z]|[a-z]|[0-9]|_|[\t|\s])+(?:\*|[\t|\s])+)[\t|\s]*((?:[A-Z]|[a-z]|[0-9]|_|(?:\[.*\]))+);', text)
    if res is not None:
        tmp = list(res.groups())
        # 型とメンバー名の前後にある空白文字を削除し、タブ文字をスペースに変換する
        formatted = [s.replace("\t"," ").strip() for s in tmp]
        return formatted
    return None

def append_struct_member_type(list):
    tmp = list
    if '*' in list[0]:
        tmp.append(MemberType.POINTER)
        return tmp
    if '[' in list[1] and ']' in list[1]:
        tmp.append(MemberType.ARRAY)
        return tmp
    tmp.append(MemberType.NORMAL)
    return tmp

def create_or_get_element(list, structname):
    for e in list:
        if structname == e[0]:
            return e
    e = [structname]
    list.append(e)
    return e

def add_member(element, member):
    element.append(member)
    #print(element)

template_elif = """else if (trcdata_id == {TRCID}) {{
		struct {structname} *p;

		p = (struct {structname} *)trcdata;
		printf("{STRUCTNAME}  ");
{prints}
	}} """

template_printf_2args = """\t\tprintf("{variable} {printformat}  ", p->{variable}, p->{variable});"""
template_printf_string = """\t\tprintf("{variable} {printformat}  ", p->{variable});"""
template_printf_ptr = """\t\tprintf("{variable} {printformat}  ", (void *)p->{variable});"""

def getprintformat(typelist, strtype, membertype):
    if membertype == MemberType.ARRAY:
        strtype = '__ARRAY__'
    if membertype == MemberType.POINTER:
        strtype = '__PTR__'
    for t in typelist:
        if t["type"] == strtype:
            return t["print_string"]
    print("warn type undefined.", strtype, membertype, file=sys.stderr)
    return "%p" # とりあえず返す

def stripvariablename(variablename):
    tmp = re.sub(r'\[.*\]', "", variablename)
    return tmp

def print_c_code(template_all, typelist, structlist):
    out2 = "	"
    for e in structlist:
        out = ''
        for e2 in e[1:]:
            if e2[2] == MemberType.NORMAL:
                printstr = template_printf_2args.format(variable=stripvariablename(e2[1]), printformat=getprintformat(typelist, e2[0], e2[2]))
            elif e2[2] == MemberType.ARRAY:
                printstr = template_printf_string.format(variable=stripvariablename(e2[1]), printformat=getprintformat(typelist, e2[0], e2[2]))
            elif e2[2] == MemberType.POINTER:
                printstr = template_printf_ptr.format(variable=stripvariablename(e2[1]), printformat=getprintformat(typelist, e2[0], e2[2]))
            else:
                print("error: unknown MemberType undefined", e2, file=sys.stderr)
            out = out + printstr + '\n'
        out2 = out2 + template_elif.format(TRCID=e[0].upper(), structname=e[0], STRUCTNAME=e[0].upper().removeprefix("HVR_T_"), prints=out)
    generated = template_all.format(TEMPLATE=out2)
    print(generated, file=sys.stdout)


def main():
    # テンプレートの読み込み
    with open(cmd_args[1],encoding='utf-8') as f:
        template_all = f.read()
    #print(template_all)

    # 型に対応するprint形式の定義の読み込み
    csv_header = ['type', 'attribute', 'print_string']
    with open(cmd_args[2], 'r',encoding="utf-8_sig") as f:
        reader = csv.DictReader(f, csv_header)
        typelist = list(reader)

    #print(typelist)

    cstate = ParseState.NONE
    cstruct = ""
    line = 0

    structlist = []

    with open(cmd_args[3], encoding="utf-8") as file:
        text_all=file.readlines()

    for t in text_all:
        line = line + 1
        lres, matchstrs = parseline(t)
        if cstate == ParseState.NONE:
            if lres == LineType.DEFINE:
    	        pass
            elif lres == LineType.STRUCT_START:
                cstate = ParseState.START
                cstruct = matchstrs[0]
                create_or_get_element(structlist, cstruct)
            elif lres == LineType.STRUCT_END:
                print("error1", line, file=sys.stderr)
            else:
                pass
        elif cstate == ParseState.START:
            if lres == LineType.STRUCT_MEMBER:
                cstate = ParseState.MEMBER
                e = create_or_get_element(structlist, cstruct)
                add_member(e, matchstrs)
            elif lres == LineType.STRUCT_END:
                print("warn: no member found in struct", line, file=sys.stderr)
                cstate = ParseState.NONE
            elif lres == LineType.OTHER:
                pass
            else:
                print("error2:", cstate, lres, matchstrs, file=sys.stderr)
        elif cstate == ParseState.MEMBER:
            if lres == LineType.STRUCT_MEMBER:
                e = create_or_get_element(structlist, cstruct)
                add_member(e, matchstrs)
            elif lres == LineType.STRUCT_END:
                cstate = ParseState.NONE
            elif lres == LineType.OTHER:
                pass
            else:
                print("error3", file=sys.stderr)
    
    print_c_code(template_all, typelist, structlist)

if __name__ == "__main__":
	main()
