"""Create a four-panel board from the downloaded eyewear references."""

from pathlib import Path

from PIL import Image, ImageDraw, ImageOps


FOLDER = Path(
    r"D:\codex\projects\智能眼镜\figures\reference-images\apple-style-eyewear"
)
ITEMS = [
    ("even-g1_front-rounded-frame.jpg", "Even G1 - hinge / front detail"),
    ("even-g1_material-temple-detail.jpg", "Even G1 - side profile"),
    ("lindberg-thintanium_5504.png", "LINDBERG - minimal titanium"),
    ("mykita-yotam_matte-silver.jpg", "MYKITA - matte silver"),
]


def main() -> None:
    board = Image.new("RGB", (1600, 1200), "#F1F1EF")
    draw = ImageDraw.Draw(board)

    for index, (filename, label) in enumerate(ITEMS):
        column, row = index % 2, index // 2
        x, y = column * 800, row * 600
        image = Image.open(FOLDER / filename).convert("RGB")
        image = ImageOps.contain(image, (720, 500))
        paste_x = x + (800 - image.width) // 2
        paste_y = y + 48 + (500 - image.height) // 2
        board.paste(image, (paste_x, paste_y))
        draw.text((x + 40, y + 20), label, fill="#202020")

    destination = FOLDER / "apple-style-eyewear_reference-board.jpg"
    board.save(destination, quality=94)
    print(destination)


if __name__ == "__main__":
    main()
