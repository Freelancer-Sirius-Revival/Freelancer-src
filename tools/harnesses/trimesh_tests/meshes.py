"""UTF files for the TriMesh test: a reader and writer of the UTF container, and the synthetic
meshes built from stock ones.

No stock TriMesh has more than one face group, so the paths that compact several groups need a
made one: two_groups.3db holds the geometry of FX/MISC/tlrtube.3db with its face list split into
two groups (the first keeps the edge arrays)."""

from __future__ import annotations

import struct
from pathlib import Path

HEADER = struct.Struct("<4sIIIIIIIIIIIII")
NODE = struct.Struct("<11I")
DIRECTORY = 0x10
LEAF = 0x80

# A node is (name, children) for a directory and (name, bytes) for a leaf.
Node = tuple


def read_utf(path: Path) -> Node:
    data = path.read_bytes()
    fields = HEADER.unpack_from(data, 0)
    if fields[0] != b"UTF ":
        raise ValueError(f"{path} is not a UTF file")
    node_offset, string_offset, data_offset = fields[2], fields[6], fields[9]

    def name_at(offset: int) -> str:
        start = string_offset + offset
        return data[start:data.index(b"\0", start)].decode("latin-1")

    def node_at(offset: int) -> Node:
        peer, name, flags, _, child, _, size = NODE.unpack_from(data, node_offset + offset)[:7]
        if flags & DIRECTORY:
            children = []
            current = child
            while current:
                children.append(node_at(current))
                current = NODE.unpack_from(data, node_offset + current)[0]
            return (name_at(name), children)
        return (name_at(name), data[data_offset + child:data_offset + child + size])

    return node_at(0)


def write_utf(root: Node) -> bytes:
    nodes: list[list[int]] = []
    strings = bytearray()
    blob = bytearray()
    string_offsets: dict[str, int] = {}

    def string(name: str) -> int:
        if name not in string_offsets:
            string_offsets[name] = len(strings)
            strings.extend(name.encode("latin-1") + b"\0")
        return string_offsets[name]

    def add(node: Node) -> int:
        index = len(nodes)
        name, content = node
        entry = [0, string(name), 0, 0, 0, 0, 0, 0, 0, 0, 0]
        nodes.append(entry)
        if isinstance(content, list):
            entry[2] = DIRECTORY
            previous = None
            for child in content:
                child_index = add(child)
                if previous is None:
                    entry[4] = child_index * NODE.size
                else:
                    nodes[previous][0] = child_index * NODE.size
                previous = child_index
        else:
            entry[2] = LEAF
            entry[4] = len(blob)
            allocated = (len(content) + 3) & ~3
            entry[5], entry[6], entry[7] = allocated, len(content), len(content)
            blob.extend(content + b"\0" * (allocated - len(content)))
        return index

    add(root)
    node_block = b"".join(NODE.pack(*entry) for entry in nodes)
    while len(strings) % 4:
        strings.append(0)
    node_offset = HEADER.size
    string_offset = node_offset + len(node_block)
    data_offset = string_offset + len(strings)
    header = HEADER.pack(b"UTF ", 0x101, node_offset, len(node_block), 0, NODE.size, string_offset,
                         len(strings), len(strings), data_offset, 0, 0, 0, 0)
    return header + node_block + bytes(strings) + bytes(blob)


def child(node: Node, name: str) -> Node:
    for entry in node[1]:
        if entry[0] == name:
            return entry
    raise KeyError(name)


def two_groups(source: Path) -> bytes:
    """The single list group of source split into two groups of whole triangles."""
    root = read_utf(source)
    mesh = child(root, "Mesh")
    geometry = child(mesh, "Geometry")
    kept = [leaf for leaf in geometry[1] if not leaf[0].startswith("UV0_")
            or leaf[0] == "UV0_indices"]
    group = child(child(mesh, "Face_groups"), "Group0")
    indices = child(group, "Face_indices")[1]
    triangles = len(indices) // 6
    half = (triangles // 2) * 6
    material = child(group, "Material_name")
    first = ("Group0", [material, ("Face_indices", indices[:half]), child(group, "Edge_indices"),
                        child(group, "Edge_angles")])
    second = ("Group1", [material, ("Face_indices", indices[half:])])
    groups = ("Face_groups", [("Count", struct.pack("<I", 2)), first, second])
    return write_utf(("\\", [("Mesh", [groups, ("Geometry", kept)])]))


def write_index_part(out_dir: Path) -> Path:
    """Five triangles in three VMesh groups. The part includes only the last two groups."""
    name = "index_start.lod0.vms"
    mesh_crc = 0xEF5FE066  # DACOM_CRC::GetCRC32(name)
    vertices = [(0, 0), (1, 0), (1, 1), (0, 1), (-1, 1), (-1, 0), (-1, -1)]
    groups = [(0, 1, 2, 0, 2, 3), (0, 3, 4, 0, 4, 5), (0, 5, 6)]
    indices = sum(groups, ())
    # VmeshDataHeader and facegroup-relative triangle lists. Interleave positions and
    # normals so the channel stride differs from the size of one element.
    xyz_normal = 0x002 | 0x010  # D3DFVF_XYZ | D3DFVF_NORMAL
    header = struct.pack("<II4H", 1, 4, len(groups), len(indices), xyz_normal, len(vertices))
    records = b"".join(struct.pack("<I4H", 0, 0, max(group), len(group), 0) for group in groups)
    corners = struct.pack(f"<{len(indices)}H", *indices)
    streams = b"".join(struct.pack("<6f", x, y, 0, 0, 0, 1) for x, y in vertices)
    # VmeshRef starts at group 1 and index 6. All indices are relative to vertex zero.
    start = len(groups[0])
    ref = struct.pack("<II6H10f", 60, mesh_crc, 0, len(vertices), start, len(indices) - start,
                      1, len(groups) - 1, 1, -1, 1, -1, 0, 0, 0, 0, 0, 1.5)
    library = ("VMeshLibrary", [(name, [("VMeshData", header + records + corners + streams)])])
    part = ("VMeshPart", [("VMeshRef", ref)])
    out_dir.mkdir(parents=True, exist_ok=True)
    target = out_dir / "index_start.3db"
    target.write_bytes(write_utf(("\\", [library, part])))
    return target


def write_meshes(data_dir: Path, out_dir: Path) -> list[Path]:
    out_dir.mkdir(parents=True, exist_ok=True)
    target = out_dir / "two_groups.3db"
    target.write_bytes(two_groups(data_dir / "FX/MISC/tlrtube.3db"))
    return [target]
