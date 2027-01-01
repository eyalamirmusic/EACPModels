"""Makes the realistic human's file small: pack() rewrites a finished .glb.

  Face shapes   Changes too small to see are left out, and the rest are sparse, with
                normals in bytes.
  Points        Normals, tangents, weights and texture coordinates in 16 bits
                (KHR_mesh_quantization). Places keep all of theirs.
  Pictures      Those without alpha as JPEG. "light" halves every picture.
  Extras        Those of the nodes, which are MPFB's own notes, are left out.
"""

import json
import tempfile
from pathlib import Path

import bpy
import numpy as np

from HumanSkin import Glb

BYTE, SHORT, UNSIGNED_SHORT, UNSIGNED_INT, FLOAT = 5120, 5122, 5123, 5125, 5126
TYPES = {5120: np.int8, 5121: np.uint8, 5122: np.int16, 5123: np.uint16,
         5125: np.uint32, 5126: np.float32}
WIDTHS = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}
VERTICES, INDICES = 34962, 34963

# The least that a face shape moves a point, in metres, and turns its normal.
LEAST = {"full": (0.00002, 0.012), "light": (0.00008, 0.035)}
QUALITY = {"full": 92, "light": 90}


class Packer:
    """Writes the file's data again, from nothing, into one new buffer."""

    def __init__(self, file):
        self.document, self.source = file.document, bytes(file.binary)
        self.views, self.accessors, self.binary = [], [], bytearray()
        self.copies = {}

    def read(self, index):
        accessor = self.document["accessors"][index]
        kind, width = TYPES[accessor["componentType"]], WIDTHS[accessor["type"]]
        count = accessor["count"]
        values = np.zeros((count, width), kind)

        if "bufferView" in accessor:
            values[:] = self.taken(accessor, kind, width, count)

        if "sparse" in accessor:
            sparse = accessor["sparse"]
            places = self.taken(sparse["indices"],
                                TYPES[sparse["indices"]["componentType"]], 1,
                                sparse["count"])
            values[places[:, 0]] = self.taken(
                sparse["values"], kind, width, sparse["count"])

        return values

    def taken(self, where, kind, width, count):
        view = self.document["bufferViews"][where["bufferView"]]

        if view.get("byteStride", 0) not in (0, width * np.dtype(kind).itemsize):
            raise RuntimeError("Blender does not write interleaved data")

        start = view.get("byteOffset", 0) + where.get("byteOffset", 0)
        return np.frombuffer(self.source, kind, count * width, start).reshape(-1, width)

    def view(self, data, **more):
        self.binary.extend(b"\0" * (-len(self.binary) % 4))
        self.views.append({"buffer": 0, "byteOffset": len(self.binary),
                           "byteLength": len(data), **more})
        self.binary.extend(data)
        return len(self.views) - 1

    def add(self, accessor):
        self.accessors.append(accessor)
        return len(self.accessors) - 1

    def copy(self, index, target=None):
        """An accessor as it is. Ones that are the same are written once."""
        if index not in self.copies:
            old = self.document["accessors"][index]
            more = {"target": target} if target else {}
            kept = {k: v for k, v in old.items()
                    if k not in ("bufferView", "byteOffset", "sparse")}
            self.copies[index] = self.add(
                kept | {"bufferView": self.view(self.read(index).tobytes(), **more)})

        return self.copies[index]

    def rounded(self, index, kind):
        """An attribute as whole numbers of 16 bits that stand for 0 or -1 to 1."""
        values = self.read(index)
        scale = np.iinfo(TYPES[kind]).max
        whole = np.rint(np.clip(values, -1, 1) * scale).astype(TYPES[kind])
        padded = np.zeros((len(whole), (whole.shape[1] + 1) // 2 * 2), whole.dtype)
        padded[:, :whole.shape[1]] = whole
        view = self.view(padded.tobytes(), target=VERTICES,
                         byteStride=padded.shape[1] * padded.itemsize)
        return self.add({"bufferView": view, "componentType": kind, "normalized": True,
                         "count": len(whole),
                         "type": self.document["accessors"][index]["type"]})

    def sparse(self, values, chosen, kind):
        """Only the chosen ones of a face shape's changes; all others are zero."""
        places = np.flatnonzero(chosen)
        places = places if places.size else np.zeros(1, int)
        kept = np.where(chosen[places, None], values[places], 0).astype(TYPES[kind])
        small = len(values) < 65535
        indices = self.view(places.astype(np.uint16 if small else np.uint32).tobytes())
        accessor = {
            "componentType": kind, "count": len(values), "type": "VEC3",
            "sparse": {"count": len(places), "indices": {
                "bufferView": indices,
                "componentType": UNSIGNED_SHORT if small else UNSIGNED_INT},
                "values": {"bufferView": self.view(kept.tobytes())}}}

        if kind == FLOAT:
            low, high = np.minimum(kept.min(axis=0), 0), np.maximum(kept.max(axis=0), 0)

            if len(places) == len(values):
                low, high = kept.min(axis=0), kept.max(axis=0)

            accessor |= {"min": low.tolist(), "max": high.tolist()}
        else:
            accessor["normalized"] = True

        return self.add(accessor)

    def primitive(self, primitive, least):
        primitive["indices"] = self.copy(primitive["indices"], INDICES)
        attributes = primitive["attributes"]

        for name, index in attributes.items():
            if name in ("NORMAL", "TANGENT"):
                attributes[name] = self.rounded(index, SHORT)
            elif name == "WEIGHTS_0":
                attributes[name] = self.rounded(index, UNSIGNED_SHORT)
            elif name.startswith("TEXCOORD") and self.fits(index):
                attributes[name] = self.rounded(index, UNSIGNED_SHORT)
            else:
                attributes[name] = self.copy(index, VERTICES)

        for shape in primitive.get("targets", []):
            moves = self.read(shape["POSITION"])
            shape["POSITION"] = self.sparse(
                moves, np.linalg.norm(moves, axis=1) > least[0], FLOAT)

            if "NORMAL" in shape:
                turns = self.read(shape["NORMAL"])
                whole = np.rint(np.clip(turns, -1, 1) * 127)
                shape["NORMAL"] = self.sparse(
                    whole, np.linalg.norm(turns, axis=1) > least[1], BYTE)

    def fits(self, index):
        values = self.read(index)
        return values.min() >= 0 and values.max() <= 1

    def picture(self, image, folder, detail):
        view = self.document["bufferViews"][image["bufferView"]]
        start = view.get("byteOffset", 0)
        data = self.source[start:start + view["byteLength"]]
        solid = image["mimeType"] == "image/jpeg" or data[25] == 2

        if detail == "light" or (solid and image["mimeType"] == "image/png"):
            data = repainted(data, solid, folder, detail)
            image["mimeType"] = "image/jpeg" if solid else "image/png"

        image["bufferView"] = self.view(data)


def repainted(data, solid, folder, detail):
    """A picture's file made again: as a JPEG if it is solid, and half as large for
    "light"."""
    before, after = Path(folder) / "before", Path(folder) / "after"
    before.write_bytes(data)
    image = bpy.data.images.load(str(before))
    image.colorspace_settings.name = "Non-Color"
    image.alpha_mode = "CHANNEL_PACKED"

    if detail == "light":
        image.scale(image.size[0] // 2, image.size[1] // 2)

    image.file_format = "JPEG" if solid else "PNG"
    image.save(filepath=str(after), quality=QUALITY[detail])
    bpy.data.images.remove(image)
    return after.read_bytes()


def pack(path, detail="full"):
    file = Glb(path)
    before = path.stat().st_size
    packer = Packer(file)
    document = file.document

    for mesh in document["meshes"]:
        for primitive in mesh["primitives"]:
            packer.primitive(primitive, LEAST[detail])

    for node in document["nodes"]:
        node.pop("extras", None)

    for skin in document["skins"]:
        skin["inverseBindMatrices"] = packer.copy(skin["inverseBindMatrices"])

    with tempfile.TemporaryDirectory() as folder:
        for image in document["images"]:
            packer.picture(image, folder, detail)

    document["bufferViews"], document["accessors"] = packer.views, packer.accessors
    file.binary = packer.binary

    for key in ("extensionsUsed", "extensionsRequired"):
        document[key] = sorted({*document.get(key, ()), "KHR_mesh_quantization"})

    file.write()
    print(f"# packed from {before} to {path.stat().st_size} bytes, "
          f"{len(json.dumps(document))} of them text")
