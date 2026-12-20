r"""Writes the whole `curvy` Python module as sorted text: submodules, classes, functions, methods, properties, enum values, constants,
with their docstrings (pybind11 puts each overload's signature at the head of its docstring, in overload order).

The module only exists inside curvy (it is embedded), so this runs in curvy's Python: `ScriptApiTest` (tests/test_scriptapi.cpp) runs it
and compares the text with tests/data/curvyPythonApi.txt. In the app's console: `exec(open(r"tools/dumpPythonApi.py").read());
print(dump_api(curvy))`.
"""
import inspect
import re
import types

_ADDRESS = re.compile(r" at 0x[0-9A-Fa-f]+")


def _doc(value):
    doc = getattr(value, "__doc__", None)
    if not isinstance(doc, str) or not doc.strip():
        return []
    return ["    | " + line.rstrip() for line in _ADDRESS.sub(" at 0x?", doc.strip("\n")).splitlines()]


def _kind(value):
    if isinstance(value, property):
        return "property(" + ("get" if value.fget else "") + ("/set" if value.fset else "") + ")"
    if isinstance(value, staticmethod):
        return "staticmethod"
    if isinstance(value, classmethod):
        return "classmethod"
    return type(value).__name__


def _constant(value):
    if value is None or isinstance(value, (bool, int, float, str)):
        return repr(value)
    return None


def _dump_class(cls, path, out):
    bases = ", ".join(b.__module__ + "." + b.__qualname__ for b in cls.__bases__)
    out.append("class " + path + "(" + bases + ")")
    out.extend(_doc(cls))
    members = getattr(cls, "__members__", None)
    if isinstance(members, dict):
        out.append("  enum " + ", ".join("%s=%d" % (name, int(v)) for name, v in sorted(members.items(), key=lambda m: int(m[1]))))
    for name in sorted(cls.__dict__):
        if name.startswith("__") and name not in ("__init__", "__call__", "__iter__", "__len__", "__getitem__", "__setitem__", "__eq__",
                                                  "__repr__", "__str__", "__contains__", "__enter__", "__exit__", "__hash__", "__int__"):
            continue
        value = cls.__dict__[name]
        if name == "__hash__" and value is None:
            out.append("  " + path + ".__hash__ = None")
            continue
        constant = _constant(value)
        if constant is not None:
            out.append("  " + path + "." + name + " = " + constant)
            continue
        if isinstance(value, cls):
            out.append("  " + path + "." + name + " = <" + cls.__qualname__ + " value>")
            continue
        if inspect.isclass(value):
            _dump_class(value, path + "." + name, out)
            continue
        out.append("  " + path + "." + name + ": " + _kind(value))
        out.extend(_doc(value.fget if isinstance(value, property) and not getattr(value, "__doc__", None) else value))


def _dump_module(module, path, out, seen):
    if id(module) in seen:
        return
    seen.add(id(module))
    out.append("module " + path)
    out.extend(_doc(module))
    submodules = []
    for name in sorted(vars(module)):
        if name.startswith("__"):
            continue
        value = vars(module)[name]
        if isinstance(value, types.ModuleType):
            if getattr(value, "__name__", "").startswith("curvy"):
                submodules.append((name, value))
            else:
                out.append(path + "." + name + " = module " + value.__name__)
            continue
        if inspect.isclass(value):
            _dump_class(value, path + "." + name, out)
            continue
        constant = _constant(value)
        if constant is not None:
            out.append(path + "." + name + " = " + constant)
            continue
        out.append(path + "." + name + ": " + _kind(value))
        out.extend(_doc(value))
    for name, value in submodules:
        _dump_module(value, path + "." + name, out, seen)


def dump_api(module):
    out = []
    _dump_module(module, module.__name__, out, set())
    return "\n".join(out) + "\n"
