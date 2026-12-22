import re

input_obj = "assembly.obj"
vertices, uvs, normals = [], [], []
parts = {}
current_part = "default"

with open(input_obj, "r", encoding="utf-8", errors="ignore") as f:
    for line in f:
        if line.startswith("v "):
            vertices.append(line)
        elif line.startswith("vt "):
            uvs.append(line)
        elif line.startswith("vn "):
            normals.append(line)
        elif line.startswith("o "):  # Split ONLY on top-level object tags, ignore 'g ' sub-groups
            raw_name = line[2:].strip()
            # Keep only the parent part name before ':' (e.g., "Gear_1:Solid1" -> "Gear_1")
            base_name = raw_name.split(":")[0]
            current_part = re.sub(r"[^\w\-_.]", "_", base_name) or "part"
            parts.setdefault(current_part, [])
        elif line.startswith("f "):
            parts.setdefault(current_part, []).append(line)

for part_name, faces in parts.items():
    if not faces:
        continue
    v_map, vt_map, vn_map = {}, {}, {}
    out_v, out_vt, out_vn, out_f = [], [], [], []

    for face in faces:
        tokens = face.strip().split()[1:]
        new_tokens = []
        for tok in tokens:
            indices = tok.split("/")
            v_idx = int(indices[0]) - 1
            if v_idx not in v_map:
                v_map[v_idx] = len(out_v) + 1
                out_v.append(vertices[v_idx])
            new_tok = str(v_map[v_idx])

            if len(indices) > 1 and indices[1]:
                vt_idx = int(indices[1]) - 1
                if vt_idx not in vt_map:
                    vt_map[vt_idx] = len(out_vt) + 1
                    out_vt.append(uvs[vt_idx])
                new_tok += f"/{vt_map[vt_idx]}"
            elif len(indices) > 2:
                new_tok += "/"

            if len(indices) > 2 and indices[2]:
                vn_idx = int(indices[2]) - 1
                if vn_idx not in vn_map:
                    vn_map[vn_idx] = len(out_vn) + 1
                    out_vn.append(normals[vn_idx])
                new_tok += f"/{vn_map[vn_idx]}"

            new_tokens.append(new_tok)
        out_f.append("f " + " ".join(new_tokens) + "\n")

    with open(f"{part_name}.obj", "w", encoding="utf-8") as out:
        out.writelines(out_v)
        out.writelines(out_vt)
        out.writelines(out_vn)
        out.writelines(out_f)
    print(f"Exported {part_name}.obj ({len(out_f)} faces)")
