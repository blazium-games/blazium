"""Makes a CrashReporter that does nothing from the class reference of the real one."""

import xml.etree.ElementTree as ET

import methods

# Type in the class reference: C++ type of an argument, C++ type of a result, result.
TYPES = {
    "bool": ("bool", "bool", "false"),
    "int": ("int64_t", "int64_t", "0"),
    "float": ("double", "double", "0.0"),
    "String": ("const String &", "String", "String()"),
    "Dictionary": ("const Dictionary &", "Dictionary", "Dictionary()"),
    "Dictionary[]": ("const TypedArray<Dictionary> &", "TypedArray<Dictionary>", "TypedArray<Dictionary>()"),
    "void": ("", "void", ""),
}
VARIANTS = {"bool": "BOOL", "int": "INT", "float": "FLOAT", "String": "STRING", "Dictionary": "DICTIONARY"}


def default_value(text):
    return "String()" if text == '""' else text


def make_stub(root):
    declarations = []
    binds = []
    enums = {}

    for method in root.iterfind("methods/method"):
        name = method.get("name")
        result = method.find("return")
        if result.get("enum") == "Error":
            result_type, value = "Error", "ERR_UNAVAILABLE"
        else:
            _, result_type, value = TYPES[result.get("type")]
        params = sorted(method.iterfind("param"), key=lambda param: int(param.get("index")))
        arguments = ", ".join(TYPES[param.get("type")][0].rstrip() for param in params)
        const = " const" if "const" in (method.get("qualifiers") or "") else ""
        body = f"{{ return {value}; }}" if value else "{}"
        declarations.append(f"\t{result_type} {name}({arguments}){const} {body}")

        names = "".join(f', "{param.get("name")}"' for param in params)
        defaults = "".join(
            f", DEFVAL({default_value(param.get('default'))})" for param in params if param.get("default") is not None
        )
        binds.append(f'\tClassDB::bind_method(D_METHOD("{name}"{names}), &CrashReporter::{name}{defaults});')

    for signal in root.iterfind("signals/signal"):
        params = sorted(signal.iterfind("param"), key=lambda param: int(param.get("index")))
        infos = "".join(
            f', PropertyInfo(Variant::{VARIANTS[param.get("type")]}, "{param.get("name")}")' for param in params
        )
        binds.append(f'\tADD_SIGNAL(MethodInfo("{signal.get("name")}"{infos}));')

    for constant in root.iterfind("constants/constant"):
        enums.setdefault(constant.get("enum"), []).append((constant.get("name"), constant.get("value")))
        binds.append(f"\tBIND_ENUM_CONSTANT({constant.get('name')});")

    lines = ['#include "core/object/class_db.h"', '#include "core/variant/typed_array.h"', ""]
    lines += ["class CrashReporter : public Object {", "\tGDCLASS(CrashReporter, Object);", "", "public:"]
    for enum, values in enums.items():
        lines += [f"\tenum {enum} {{", *(f"\t\t{name} = {value}," for name, value in values), "\t};", ""]
    lines += declarations
    lines += ["", "protected:", "\tstatic void _bind_methods();", "};", ""]
    lines += [f"VARIANT_ENUM_CAST(CrashReporter::{enum});" for enum in enums]
    lines += ["", "inline void CrashReporter::_bind_methods() {", *binds, "}"]
    return "\n".join(lines) + "\n"


def build_stub(target, source, env):
    with methods.generated_wrapper(str(target[0])) as file:
        file.write(make_stub(ET.parse(str(source[0])).getroot()))
