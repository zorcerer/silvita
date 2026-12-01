#!/usr/bin/env python3
"""Dump an OpenAPI operation (by operationId) with $refs resolved to a compact form."""
import json, sys
spec = json.load(open(sys.argv[1]))
want = set(sys.argv[2:])
comps = spec["components"]["schemas"]
def res(s, depth, seen):
    if not isinstance(s, dict): return s
    if "$ref" in s:
        name = s["$ref"].split("/")[-1]
        if name in seen or depth > 5: return f"<{name}>"
        return {"$": name, **res(comps[name], depth+1, seen | {name})}
    out = {}
    for k, v in s.items():
        if k in ("examples", "example", "$schema"): continue
        if k == "description" and isinstance(v, str): v = v[:240]
        if isinstance(v, dict): out[k] = res(v, depth, seen)
        elif isinstance(v, list): out[k] = [res(x, depth, seen) for x in v]
        else: out[k] = v
    return out
def compact(s, ind=0):
    pad = "  " * ind
    if not isinstance(s, dict): return pad + str(s)
    lines = []
    name = s.get("$", "")
    t = s.get("type", "")
    if "properties" in s:
        req = set(s.get("required", []))
        lines.append(f"{pad}{name} object" + (f" -- {s['description']}" if s.get('description') else ""))
        for p, ps in s["properties"].items():
            desc = ps.get("description", "") if isinstance(ps, dict) else ""
            pt = ps.get("type", ps.get("$", "")) if isinstance(ps, dict) else ""
            en = ps.get("enum") if isinstance(ps, dict) else None
            fmt = ps.get("format", "") if isinstance(ps, dict) else ""
            lines.append(f"{pad}  {p}{'*' if p in req else ''}: {pt} {fmt} {('enum='+str(en)) if en else ''} {('// '+desc) if desc else ''}")
            if isinstance(ps, dict):
                sub = ps.get("items") if ps.get("type") == "array" else ps
                if isinstance(sub, dict) and ("properties" in sub or "oneOf" in sub or "anyOf" in sub):
                    lines.append(compact(sub, ind+2))
    elif "oneOf" in s or "anyOf" in s:
        for v in s.get("oneOf", s.get("anyOf", [])): lines.append(compact(v, ind+1))
    else:
        lines.append(pad + json.dumps(s)[:300])
    return "\n".join(lines)
for path, item in spec["paths"].items():
    for m, op in item.items():
        if not isinstance(op, dict) or op.get("operationId") not in want: continue
        print(f"===== {m.upper()} {path} ({op['operationId']})")
        print("security:", op.get("security"), "| x-silo:", {k:v for k,v in op.items() if k.startswith("x-")})
        print("desc:", (op.get("description") or op.get("summary") or "")[:1500])
        for p in op.get("parameters", []):
            p = res(p, 0, set())
            print(f"  param {p.get('in')} {p.get('name')}{'*' if p.get('required') else ''}: {p.get('schema',{}).get('type','')} {p.get('schema',{}).get('enum','') or ''} // {p.get('description','')[:200]}")
        rb = op.get("requestBody", {}).get("content", {})
        for ct, c in rb.items():
            print(" REQUEST", ct); print(compact(res(c.get("schema", {}), 0, set()), 1))
        for code, r in op.get("responses", {}).items():
            if not code.startswith("2"): continue
            for ct, c in r.get("content", {}).items():
                print(" RESPONSE", code, ct); print(compact(res(c.get("schema", {}), 0, set()), 1))
