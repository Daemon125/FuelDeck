"""Generate the FuelDeck layout (main gauge + option-menu target/settings) and RHMI artwork.

Layout rules reverse-engineered from the shipping ID6 apps (WarmDeck/ShiftDeck/BoostDeck):
- Every component (image/label/button) must carry a unique id, or it is dropped and the
  state's focus geometry is corrupted. ids are unique across the whole app.
- A gauge face is a display surface (components carry geometry 20/21/9/10) with no
  focusable buttons; interactive choices live in optionComponents + list-mode child
  states (buttons with no geometry auto-stack as an iDrive menu). No XML property sets
  font/colour/selection; only 20=x 21=y 9=w 10=h, plus 2=false/3=true on images.
- Labels render at one fixed HMI font size, so the large hero gallon figures are drawn as
  pre-rendered digit image tiles (like ShiftDeck's RPM), composited from 4 cells each.
"""
from io import BytesIO
from itertools import count
from pathlib import Path
from xml.etree import ElementTree as ET
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1] / "native" / "manifests"
W, H = 1200, 430          # background image, placed at (32,14)
DIGIT_BASE = 58210        # image ids 58210..58222 : '0'-'9', '.', '-', blank
CELL_W, CELL_H = 54, 116  # one hero digit cell
GLYPHS = "0123456789.-"

_ids = count(200)         # component id allocator, unique within the app


def nid():
    return str(next(_ids))


def hero_font(size):
    for path in ("/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf",
                 "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"):
        if Path(path).exists():
            return ImageFont.truetype(path, size)
    return ImageFont.load_default()


def position(component, x, y, w, h):
    props = ET.SubElement(component, "properties")
    for pid, value in ((20, x), (21, y), (9, w), (10, h)):
        ET.SubElement(props, "property", id=str(pid), value=str(value))


def image_component(parent, model, x, y, w, h):
    el = ET.SubElement(parent, "image", id=nid(), model=str(model))
    position(el, x, y, w, h)
    ET.SubElement(el.find("properties"), "property", id="2", value="false")
    ET.SubElement(el.find("properties"), "property", id="3", value="true")
    return el


def main():
    doc = ET.Element("pluginApps")
    app = ET.SubElement(doc, "pluginApp", applicationType="VehicleInformation",
                        applicationWeight="208", text="FuelDeck")
    entry = ET.SubElement(app, "entryButton", id="1", action="10")
    ET.SubElement(ET.SubElement(entry, "properties"), "property", id="23", value="2")

    actions = ET.SubElement(app, "actions")
    ET.SubElement(actions, "hmiAction", id="10", target="100")   # entry -> main gauge
    ET.SubElement(actions, "hmiAction", id="40", target="101")   # option -> fuel target
    ET.SubElement(actions, "hmiAction", id="44", target="102")   # option -> settings
    for sid, dst in ((45, 103), (46, 104), (47, 105)):           # settings value -> +/- chooser
        ET.SubElement(actions, "hmiAction", id=str(sid), target=str(dst))
    # raAction ids share the model id space (a raDataModel shadows a same-numbered action),
    # so the +/- actions use 80-85, clear of the value/strip models 52-59.
    for a in (41, 42, 43, 80, 81, 82, 83, 84, 85):               # plugin raAction callbacks
        ET.SubElement(actions, "raAction", id=str(a))

    models = ET.SubElement(app, "models")
    ET.SubElement(models, "imageIdModel", id="65", imageId="58200")   # background
    for i in range(52, 60):                                           # strip 52-55, target 56, settings 57-59
        ET.SubElement(models, "raDataModel", id=str(i), modelType="Richtext")
    for i in range(70, 78):                                           # hero digit cells: E85 70-73, 91 74-77
        ET.SubElement(models, "imageIdModel", id=str(i), imageId=str(DIGIT_BASE + 12))

    states = ET.SubElement(app, "hmiStates")

    # ---- Main gauge: display surface, no focusable components ----
    main_state = ET.SubElement(states, "hmiState", id="100", text="FuelDeck")
    opts = ET.SubElement(main_state, "optionComponents")
    ET.SubElement(opts, "button", id=nid(), action="40", text="Fuel target")
    ET.SubElement(opts, "button", id=nid(), action="44", text="FuelDeck settings")
    content = ET.SubElement(main_state, "components")

    def label(model, geom, text=None):
        el = ET.SubElement(content, "label", id=nid())
        if model is not None:
            el.set("model", str(model))
        if text is not None:
            el.set("text", text)
        position(el, *geom)

    image_component(content, 65, 32, 14, W, H)

    # Current target, top-left above the hero panel
    label(56, (80, 30, 600, 40))

    # Hero: gallons to add, drawn as large digit tiles with a small "gal" inline.
    def hero(cx, caption, base_model):
        label(None, (cx, 90, 340, 40), caption)
        for i in range(4):
            image_component(content, base_model + i, cx + i * CELL_W, 132, CELL_W, CELL_H)
        label(None, (cx + 4 * CELL_W + 12, 198, 150, 44), "gal")
    hero(96, "E85", 70)
    hero(688, "91 octane", 74)

    # Bottom strip
    strip = (("In tank", 52), ("Ethanol now", 53), ("Fuel level", 54), ("After fill", 55))
    for i, (caption, model) in enumerate(strip):
        x = 96 + i * 284
        label(None, (x, 342, 250, 30), caption)
        label(model, (x, 374, 250, 44))

    # ---- Fuel target chooser: list-mode menu (no geometry) ----
    target = ET.SubElement(states, "hmiState", id="101", parentId="100", text="Fuel target")
    tc = ET.SubElement(target, "components")
    ET.SubElement(tc, "label", id=nid(), model="56")          # header: current target
    for name, act in (("E30", 41), ("E40", 42), ("E50", 43)):
        ET.SubElement(tc, "button", id=nid(), action=str(act), text=name)

    # ---- Settings: list-mode menu (no geometry) ----
    # Settings (BoostDeck state 520 pattern): the page is three model-driven value buttons,
    # each opening a tiny Lower/Raise chooser. Small contiguous lists keep iDrive list focus
    # reliable, and the +/- reuse the existing raAction handlers 51-56 (no plugin change).
    settings = ET.SubElement(states, "hmiState", id="102", parentId="100", text="FuelDeck settings")
    sg = ET.SubElement(settings, "components")
    for value_model, act in ((57, 45), (58, 46), (59, 47)):      # button text comes from the value model
        ET.SubElement(sg, "button", id=nid(), action=str(act), text="", model=str(value_model))

    def adjuster(state_id, title, value_model, minus, plus):
        st = ET.SubElement(states, "hmiState", id=str(state_id), parentId="102", text=title)
        c = ET.SubElement(st, "components")
        ET.SubElement(c, "label", id=nid(), model=str(value_model))   # current value, updates live on +/-
        ET.SubElement(c, "button", id=nid(), action=str(minus), text="Lower")
        ET.SubElement(c, "button", id=nid(), action=str(plus), text="Raise")
    adjuster(103, "E85 pump %", 57, 80, 81)
    adjuster(104, "91 octane %", 58, 82, 83)
    adjuster(105, "Tank size", 59, 84, 85)

    ET.indent(doc, space="  ")
    ET.ElementTree(doc).write(ROOT / "FuelDeck.xml", encoding="utf-8", xml_declaration=True)

    with ZipFile(ROOT / "FuelDeck_ALL_Images.zip", "w", ZIP_DEFLATED) as archive:
        # Background: two rounded panels with a divider between the heroes.
        bg = Image.new("RGBA", (W, H))
        draw = ImageDraw.Draw(bg)
        draw.rounded_rectangle((0, 64, W - 1, 300), radius=16, fill="#12161d")
        draw.line((W // 2, 96, W // 2, 276), fill="#232a35", width=2)
        draw.rounded_rectangle((0, 314, W - 1, H - 1), radius=16, fill="#12161d")
        buffer = BytesIO()
        bg.save(buffer, format="PNG", optimize=True)
        archive.writestr(ZipInfo("58200.png"), buffer.getvalue(), ZIP_DEFLATED)

        # Hero digit tiles, white glyphs centred in a transparent cell.
        font = hero_font(104)
        for i, ch in enumerate(GLYPHS):
            tile = Image.new("RGBA", (CELL_W, CELL_H), (0, 0, 0, 0))
            td = ImageDraw.Draw(tile)
            # Centre horizontally, share one baseline so '.' sits low and digits align.
            td.text((CELL_W / 2.0, CELL_H - 16), ch, font=font, fill="#ffffff", anchor="ms")
            buf = BytesIO()
            tile.save(buf, format="PNG", optimize=True)
            archive.writestr(ZipInfo("%d.png" % (DIGIT_BASE + i)), buf.getvalue(), ZIP_DEFLATED)
        blank = Image.new("RGBA", (CELL_W, CELL_H), (0, 0, 0, 0))
        buf = BytesIO()
        blank.save(buf, format="PNG", optimize=True)
        archive.writestr(ZipInfo("%d.png" % (DIGIT_BASE + 12)), buf.getvalue(), ZIP_DEFLATED)


if __name__ == "__main__":
    main()
