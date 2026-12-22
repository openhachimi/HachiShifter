"""Minimal JUCE ValueTree codec for fresh HachiShifter 0.31 analysis templates only."""
from dataclasses import dataclass, field
import io
import struct


class Long(int):
    pass


def read_int(stream):
    flag = stream.read(1)[0]
    size = flag & 127
    if size > 4:
        raise ValueError("Invalid compressed integer")
    return int.from_bytes(stream.read(size), "little") * (-1 if flag & 128 else 1)


def write_int(value):
    value = int(value)
    size = (abs(value).bit_length() + 7) // 8
    return bytes([size + 128 * (value < 0)]) + abs(value).to_bytes(size, "little")


def word(stream):
    start = stream.tell()
    raw = stream.getbuffer()
    end = start
    while raw[end]:
        end += 1
    stream.seek(end + 1)
    return bytes(raw[start:end]).decode("utf-8")


def read_value(stream):
    size = read_int(stream)
    if size < 0:
        raise ValueError("Negative property size")
    data = stream.read(size)
    if len(data) != size:
        raise ValueError("Truncated property")
    if not data:
        return None
    tag, buf = data[0], data[1:]
    if tag == 1:
        return struct.unpack("<i", buf)[0]
    if tag in (2, 3):
        return tag == 2
    if tag == 4:
        return struct.unpack("<d", buf)[0]
    if tag == 5:
        return buf.removesuffix(b"\0").decode("utf-8")
    if tag == 6:
        return Long(struct.unpack("<q", buf)[0])
    return data  # Preserve binary F0, arrays, and other opaque properties.


def value_bytes(value):
    if value is None:
        return b"\0"
    if isinstance(value, bytes):
        data = value
    elif isinstance(value, bool):
        data = bytes([2 if value else 3])
    elif isinstance(value, Long):
        data = b"\x06" + struct.pack("<q", value)
    elif isinstance(value, int):
        data = b"\x01" + struct.pack("<i", value)
    elif isinstance(value, str):
        data = b"\x05" + value.encode() + b"\0"
    else:
        data = b"\x04" + struct.pack("<d", float(value))
    return write_int(len(data)) + data


@dataclass
class Node:
    name: str
    d: dict = field(default_factory=dict)
    children: list = field(default_factory=list)

    @classmethod
    def read(cls, stream):
        tag = word(stream)
        attrs = {word(stream): read_value(stream) for _ in range(read_int(stream))}
        return cls(tag, attrs, [cls.read(stream) for _ in range(read_int(stream))])

    def encode(self):
        props = b"".join(k.encode() + b"\0" + value_bytes(v) for k, v in self.d.items())
        return (self.name.encode() + b"\0" + write_int(len(self.d)) + props +
                write_int(len(self.children)) + b"".join(n.encode() for n in self.children))

    def all(self, name):
        return [n for n in self.children if n.name == name]

    def one(self, name):
        nodes = self.all(name)
        if len(nodes) != 1:
            raise ValueError(f"Expected one {name}, found {len(nodes)}")
        return nodes[0]


def load_template(path):
    raw = path.read_bytes()
    root = Node.read(io.BytesIO(raw))
    if (root.name != "HachiShifterProject" or root.d.get("version") != 19
            or root.d.get("nativeSchemaVersion") != 2 or root.encode() != raw):
        raise ValueError("Unverified HJPX format or unequal round trip. Use the local editor.")
    return root
