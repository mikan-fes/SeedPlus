"""Convert the generated PNG into Windows icon sizes; requires Pillow."""
from pathlib import Path
from PIL import Image

folder = Path(__file__).resolve().parent
source = Image.open(folder / "AsukaSeedSetter.png").convert("RGBA")
assert source.width == source.height, "The source must be square"
assert source.getextrema()[3][0] == 0, "The source must retain its transparent background"
sizes = [(n, n) for n in (16, 20, 24, 32, 40, 48, 64, 128, 256)]
source.save(folder / "AsukaSeedSetter.ico", format="ICO", sizes=sizes)
with Image.open(folder / "AsukaSeedSetter.ico") as icon:
    assert icon.ico.sizes() == set(sizes)
print("ICO sizes:", ", ".join(str(w) for w, _ in sizes))
