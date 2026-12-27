"""The parts the phone's screens are made of, named as the game names them."""

from __future__ import annotations

from collections.abc import Iterable, Sequence

from rbf import Element

CHANNEL = "LARP_TV"  # the event channel our screens speak on; the phone's own would close it, or stop it from opening apps
DATA = "ScriptDatastoreRoot.larptv."
FOCUSED, HOVERED = "focusable.Focused", "focusable.Hovered"
Size = float | str  # pixels, "auto" for as large as the content, "*" for the rest


def words(name: str, word: str) -> Element:
    return Element(name, word=word)


def number(name: str, value: float) -> Element:
    return Element(name, value=float(value))


def typed(name: str, kind: str, *children: Element) -> Element:
    return Element(name, {"type": kind}, list(children))


def group(name: str, children: Iterable[Element]) -> Element:
    return Element(name, children=list(children))


def layout(
    width: float | None = None,
    height: float | None = None,
    across: str = "STRETCH",
    down: str = "STRETCH",
    margins: Sequence[float] = (0, 0, 0, 0),
) -> Element:
    sides = zip(("leftMargin", "topMargin", "rightMargin", "bottomMargin"), margins, strict=True)
    parts = [number(side, size) for side, size in sides if size]
    parts += [number(name, size) for name, size in (("width", width), ("height", height)) if size is not None]
    for name, size in (("widthContentMode", width), ("heightContentMode", height)):
        parts.append(words(name, "CONTENT_MODE_AUTO" if size is None else "CONTENT_MODE_RAW"))
    return group(
        "LayoutParams", [*parts, words("horizontalAlignment", f"HALIGN_{across}"), words("verticalAlignment", f"VALIGN_{down}")]
    )


def bind(member: str, path: str, kind: str = "PATH_ABSOLUTE") -> Element:
    return group(
        "Item",
        [
            group("MemberPath", [words("PathType", "PATH_LOCAL"), words("Path", member)]),
            group("BindingSetup", [words("PathType", kind), words("Path", path)]),
        ],
    )


def shown_when(path: str, up: int = 0) -> Element:
    """Visible while PATH is true: a value of the plugin, or a state of the behaviours UP elements higher."""
    if up:
        return bind("Visible", "^.^." * up + "BehaviorSet.Behaviors." + path, "PATH_LOCAL")
    return bind("Visible", DATA + path)


def _sizes(name: str, sizes: Sequence[Size]) -> Element:
    items = []
    for size in sizes:
        if size == "*":
            items.append(Element("Item"))
        elif size == "auto":
            items.append(group("Item", [words("type", "SIZING_TYPE_AUTO")]))
        else:
            items.append(group("Item", [number("size", float(size)), words("type", "SIZING_TYPE_PIXEL")]))
    return group(name, items)


def in_grid(row: int = 0, column: int = 0, rows: int = 1, columns: int = 1) -> Element:
    parts = [Element(name, value=value) for name, value in (("row", row), ("column", column)) if value]
    parts += [Element(name, value=value) for name, value in (("rowSpan", rows), ("columnSpan", columns)) if value > 1]
    spans = [word for word, count in (("ROWS_TYPE_DIFFER", rows), ("COLUMNS_TYPE_DIFFER", columns)) if count > 1]
    if spans:
        parts.append(words("ChildSpanFlags", " ".join(spans)))
    return typed("DependencyLayoutParams", "rage__GridChildParams", *parts)


def part(
    kind: str,
    name: str,
    place: Element,
    *,
    behaviors: Sequence[Element] = (),
    bindings: Sequence[Element] = (),
    special: Element | None = None,
    cell: Element | None = None,
    style: str | None = None,
    children: Sequence[Element] = (),
    more: Sequence[Element] = (),
) -> Element:
    item = typed("Item", kind, place)
    if behaviors:
        item.children.append(group("BehaviorSet", [group("Behaviors", behaviors)]))
    if bindings:
        item.children.append(group("BindingSet", [group("LinkRequests", bindings)]))
    item.children += [element for element in (special, cell) if element]
    if style:
        item.children.append(words("Style", style))
    item.children.append(words("Name", name))
    if children:
        item.children.append(group("Children", children))
    item.children += more
    return item


def grid(
    name: str, place: Element, rows: Sequence[Size], columns: Sequence[Size], children: Sequence[Element], **more
) -> Element:
    special = typed("SpecializedLayoutParams", "rage__GridParams", _sizes("columns", columns), _sizes("rows", rows))
    return part("rage__fwuiGrid", name, place, special=special, children=children, **more)


def stack(name: str, place: Element, gap: float, children: Sequence[Element], *, is_row: bool = False, **more) -> Element:
    special = typed("SpecializedLayoutParams", "rage__StackPanelParams", number("padding", gap))
    if is_row:
        special.children.append(words("orientation", "PANEL_ORIENT_HORIZONTAL"))
    return part("rage__fwuiStackPanel", name, place, special=special, children=children, **more)


def box(name: str, place: Element, *, colour: str | None = None, radius: float = 0, **more) -> Element:
    extra = [words("Color", colour)] if colour else []
    if radius:
        extra.append(group("RadiusProperties", [number("RadiusX", radius), number("RadiusY", radius)]))
    return part("UIRectangle", name, place, more=extra, **more)


def text(
    name: str,
    place: Element,
    style: str,
    *,
    label: str | None = None,
    raw: str | None = None,
    colour: str | None = None,
    size: int | None = None,
    lines: bool = False,
    align: str | None = None,
    **more,
) -> Element:
    """LABEL is a text label with words of the plugin; RAW are words that stay.

    The game reads a label once, when the text gets it. So each has a second one, LABEL_B, and a value that tells which
    of the two shows: the plugin gives the other one the new words, then turns the value over.
    """
    extra = [words("Color", colour)] if colour else []
    if align:
        extra.append(words("HAlign", align))
    if lines:
        extra.append(words("VAlign", "TOP"))
    extra.append(words("ParagraphStyle", "MULTILINE" if lines else "SINGLELINE"))
    extra.append(words("TruncationType", "ELLIPSIS"))
    if size:
        extra.append(Element("PointSize", value=size))
    if label:
        extra.append(words("Text", label))
        turned = bind("Text", DATA + label.removeprefix("LTV_").lower() + "_b")
        turned.children.append(
            typed("Converter", "rage__fwuiBoolHashValueConversion", words("OnTrue", label + "_B"), words("OnFalse", label))
        )
        more["bindings"] = [*more.get("bindings", ()), turned]
    if raw:
        extra.append(words("RawText", raw))
    return part("UIText", name, place, style=style, more=extra, **more)


def picture(name: str, place: Element, texture: str, **more) -> Element:
    special = typed("SpecializedLayoutParams", "rage__fwuiStretchParams")
    return part("UIImage", name, place, special=special, more=[words("TiledTextureId", texture)], **more)


def meter(name: str, place: Element, value: str, *, fill: str, track: str, shown: str | None = None, **more) -> Element:
    def solid(colour: str) -> Element:
        return typed("FillParameters", "rage__fwuiSolidColorParameters", words("Color", colour))

    extra = [
        group("FillProperties", [solid(fill)]),
        group("TrackProperties", [solid(track)]),
        group("RadiusProperties", [number("RadiusX", 6), number("RadiusY", 6)]),
    ]
    bindings = [bind("Value", DATA + value), *([shown_when(shown)] if shown else [])]
    return part("UIMeter", name, place, bindings=bindings, more=extra, **more)


def _tells(word: str) -> Element:
    return group("ScriptEventOp", [words("EventChannel", CHANNEL), words("HashParameter", word)])


def _follows(link: str) -> Element:
    return group("FlowOp", [words("Link", link)])


def focusable() -> Element:
    return typed("Item", "uiScreenFocusableBehavior", words("Name", "focusable"))


def navigable(*flags: str) -> Element:
    behaviour = typed("Item", "uiScreenNavigationBehavior", words("Name", "navigable"))
    if flags:
        behaviour.children.append(group("NavData", [words("Flags", " ".join(f"NAV_FLAGS_{flag}" for flag in flags))]))
    return behaviour


def selectable(word: str, link: str | None = None) -> Element:
    parts = [words("Name", "selectable"), words("Flags", "OP_TRIGGER_FLAGS_ON_SELECT"), _tells(word)]
    if link:
        parts.append(_follows(link))
    return typed(
        "Item",
        "uiScreenSelectableBehavior",
        *parts,
        words("HintText", "IB_SELECT"),
        words("Message", "rage__fwuiInputMessageAccept"),
    )


def goes_back(link: str, word: str) -> Element:
    return typed(
        "Item",
        "uiScreenHotkeyBehavior",
        words("Name", "back"),
        _tells(word),
        _follows(link),
        words("HintText", "IB_BACK"),
        words("Message", "rage__fwuiInputMessageBack"),
    )


def outlines(up_to_rows: int, up_to_columns: int) -> list[Element]:
    """The rim around a part that has the focus, and around one the mouse is on."""
    return [
        box(
            f"RECT_{state.split('.')[1]}",
            layout(),
            bindings=[shown_when(state, up=1)],
            cell=in_grid(rows=up_to_rows, columns=up_to_columns),
            style="NEWS_APP_ARTICLE_ADORNMENT_FOCUS",
        )
        for state in (HOVERED, FOCUSED)
    ]


def screen(name: str, identity: str, behaviors: Sequence[Element], children: Sequence[Element]) -> Element:
    return group(
        "UIScreen",
        [
            layout(),
            group("BehaviorSet", [group("Behaviors", behaviors)]),
            words("Name", name),
            group("Children", children),
            words("InputContextType", "PHONE"),
            group("Screen", [words("ID", identity)]),
        ],
    )


def scroller(rows: Sequence[Element], cell: Element, gap: float) -> list[Element]:
    """A list that scrolls with the focus, with the phone's scroll bar at its right."""
    whole = layout()
    nub = box("RECT_Nub", layout(margins=(10, 10, 10, 10)), style="PHONE_APP_SCROLLBAR_NUB")
    held = part("rage__fwuiPanel", "PAN_Nub_Container", whole, children=[nub])
    path = group("NubPathLocal", [group("pathElements", [words("Item", "PAN_Nub_Container")])])
    bar = part("rage__fwuiScrollBarControl", "SBAR_ScrollBar", whole, children=[held], more=[path])
    margins = group("LayoutParams", [number("topMargin", 32), number("bottomMargin", 32)])
    side = part(
        "rage__fwuiPanel",
        "PAN_ScrollBar_Container",
        margins,
        cell=cell,
        style="PHONE_APP_SCROLLBAR_RIGHT_ALIGNED",
        children=[bar],
    )
    special = typed(
        "SpecializedLayoutParams",
        "rage__ScrollViewerParams",
        words("vScrollBarVisibility", "SCROLLBAR_VISIBILITY_AUTO"),
        Element("scrollHorizontally", value=False),
    )
    sprite = typed("Item", "rage__fwuiDisplayObjectBehavior", words("SymbolName", "flash.display.Sprite"))
    content = stack("STACK_Content", layout(down="TOP", margins=(0, 32, 0, 48)), gap, rows, behaviors=[sprite])
    to_bar = group(
        "ScrollBarObjectPathLocal",
        [group("pathElements", [words("Item", way) for way in ("^", "PAN_ScrollBar_Container", "SBAR_ScrollBar")])],
    )
    view = part(
        "rage__fwuiScrollViewer",
        "SCROLL_List",
        layout(margins=(48, 0, 48, 0)),
        behaviors=[navigable("WRAPPING_Y")],
        special=special,
        cell=cell,
        children=[content],
        more=[words("MomentumType", "EASE_quadratic_EO"), words("MomentumDurationId", "LONG_SMOOTH"), to_bar],
    )
    return [side, view]
