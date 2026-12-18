"""Deduplicate eight-pixel runs in the existing scroll HUD at build time."""
from pathlib import Path


def write_tiles(src: str, out: Path, frost=None):
    prefix, tail = src.split("static const unsigned char scroll_pixels[] = {")
    literal, end = tail.split("};")
    pixels = bytes(map(int,literal.strip().rstrip(",").split(",")))
    if end.strip() or len(pixels)!=560*384*4:
        raise ValueError("Unexpected scroll HUD layout")
    if frost is not None:
        # The radial icons end at y=147 and the wheel bars begin at y=265.
        # Keep the original atlas and UVs. The art is pre-rendered from frost_hud.svg.
        from PIL import Image
        with Image.open(frost) as sprite:
            if sprite.size != (544,112) or sprite.mode != 'RGBA':
                raise ValueError("Unexpected frost HUD layout")
            art = sprite.tobytes()
        atlas = bytearray(pixels)
        for y in range(112):
            start = ((150+y)*560+8)*4
            if any(atlas[start:start+544*4]):
                raise ValueError("Frostcraft overlaps the scroll HUD")
            atlas[start:start+544*4] = art[y*544*4:(y+1)*544*4]
        pixels = bytes(atlas)
    tiles = {}
    order = []
    for i in range(0,len(pixels),32):
        tile = pixels[i:i+32]
        order.append(tiles.setdefault(tile,len(tiles)))
    if len(tiles)>65536 or b"".join(map(list(tiles).__getitem__,order))!=pixels:
        raise ValueError("Lossy scroll HUD conversion")
    header = prefix + "static const unsigned char scroll_tiles[][32] = {\n"
    header += "".join("    {"+",".join(map(str,t))+"},\n" for t in tiles)
    header += "};\nstatic const unsigned short scroll_indices[] = {\n"
    header += "".join("    "+",".join(map(str,order[i:i+40]))+",\n" for i in range(0,len(order),40))
    header += "};\n"
    out.write_text(header,encoding="ascii")
    print("Scroll HUD bytes",len(pixels),"->",len(tiles)*32+len(order)*2)
