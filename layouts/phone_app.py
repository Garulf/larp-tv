"""The screens of the YouTube app on the phone, written as the game's own apps are. Usage: phone_app.py HEADER

The plugin gives them to the game in place of screens of test apps that the game has but never opens. The words come from
text labels, the pictures from keys the plugin answers, and the rest from the values below ScriptDatastoreRoot.larptv.
"""

from __future__ import annotations

import sys
from pathlib import Path

from parts import (
    CHANNEL,
    DATA,
    FOCUSED,
    HOVERED,
    bind,
    box,
    focusable,
    follows,
    goes_back,
    grid,
    group,
    in_grid,
    layout,
    meter,
    navigable,
    outlines,
    part,
    picture,
    screen,
    scroller,
    selectable,
    shown_when,
    stack,
    tells,
    text,
    typed,
    words,
)
from rbf import Element, name64, write

CHANNELS, VIDEOS = 40, 24
NAME = "YouTube"
FLOW = "phone/app_texture_display_only/flow/app_texture_display_only"
CHANNELS_SCREEN = "phone/app_texture_display_only/screens/app_texture_display_only_main"
VIDEOS_SCREEN = "phone/app_sandbox/screens/app_sandbox_main"
PLAYER_SCREEN = "phone/app_sandbox/screens/app_sandbox_another_screen"
TITLE, DETAIL = "NEWS_APP_CARD_TITLE_TEXT_NETURAL_ENABLED", "NEWS_APP_SOURCE_TEXT"
RED = "COLOR_PHONE_OS_RED"


def page(name: str, back: tuple[str, str], heading: Element, content: list[Element], is_first: bool = False) -> Element:
    """The bar at the top with its heading, and below it the content, in row 1."""
    icon = (
        picture("IMG_Icon", layout(72, 72, "CENTER", "CENTER"), "LTV_ICON", cell=in_grid(column=1))
        if is_first
        else picture(
            "IMG_Back_Icon",
            layout(48, 48, "CENTER", "CENTER"),
            "APP_NAVIGATION_BAR_BACK",
            style="NEWS_APP_NAVIGATION_CHEVRON",
            cell=in_grid(column=1),
        )
    )
    bar = grid(
        "GRD_Navigation_Bar",
        layout(),
        ["*"],
        [32, 72, 24, "*", 48],
        [
            box("RECT_Bar", layout(), colour="COLOR_PHONE_APP_NAVIGATION_BAR_BACKGROUND", cell=in_grid(columns=5)),
            icon,
            heading,
            box("RECT_Divider", layout(height=2, down="BOTTOM"), style="PHONE_APP_DIVIDER", cell=in_grid(columns=5)),
        ],
        cell=in_grid(),
    )
    background = box("RECT_Background", layout(), style="PHONE_APP_BACKGROUND_GRADIENT_DEFAULT", cell=in_grid(rows=2))
    return screen(
        f"SCRN_LarpTv_{name}",
        f"phone_app_larptv_{name.lower()}",
        [goes_back(*back)],
        [grid("GRD_Page", layout(), [128, "*"], ["*"], [background, *content, bar])],
    )


def heading(label: str | None = None, raw: str | None = None) -> Element:
    return text(
        "TXT_Heading", layout(down="CENTER"), "PHONE_APP_NAVIGATION_BAR_TEXT", label=label, raw=raw, cell=in_grid(column=3)
    )


def card(
    name: str, height: float, rows: list, columns: list, children: list[Element], word: str, shown: str, link: str | None = None
) -> Element:
    back = box(
        "RECT_Background", layout(), style="PHONE_CARD_BACKGROUND", radius=24, cell=in_grid(rows=len(rows), columns=len(columns))
    )
    return grid(
        name,
        layout(height=height, down="TOP"),
        rows,
        columns,
        [back, *children, *outlines(len(rows), len(columns))],
        behaviors=[focusable(), selectable(word, link)],
        bindings=[shown_when(shown)],
    )


def tag(label: str, shown: str, cell: Element) -> Element:
    return grid(
        "GRD_Tag",
        layout(height=48, across="RIGHT", down="CENTER"),
        ["*"],
        [16, "auto", 16],
        [
            box("RECT_Tag", layout(), colour="COLOR_PHONE_OS_GRAY_LIGHT", radius=12, cell=in_grid(columns=3)),
            text("TXT_Tag", layout(across="CENTER", down="CENTER"), DETAIL, label=label, cell=in_grid(column=1)),
        ],
        bindings=[shown_when(shown)],
        cell=cell,
    )


def action(name: str, icon: str, word: str, shown: str, link: str | None = None) -> Element:
    """A row that does something, with a line of detail below its name."""
    return card(
        f"GRD_{name}",
        160,
        [24, "*", "*", 24],
        [28, 88, 28, "*", 28],
        [
            picture("IMG_Icon", layout(88, 88, "CENTER", "CENTER"), icon, cell=in_grid(1, 1, rows=2)),
            text("TXT_Title", layout(down="CENTER"), TITLE, label=f"LTV_{word}", cell=in_grid(1, 3)),
            text("TXT_Detail", layout(down="CENTER"), DETAIL, label=f"LTV_{word}_DETAIL", cell=in_grid(2, 3)),
        ],
        word,
        shown,
        link,
    )


def channel(index: int) -> Element:
    return card(
        f"GRD_Channel_{index}",
        120,
        ["*"],
        [28, 72, 28, "*", 28],
        [
            picture("IMG_Face", layout(72, 72, "CENTER", "CENTER"), f"LTV_CHANNEL_FACE_{index}", cell=in_grid(column=1)),
            text("TXT_Name", layout(down="CENTER"), TITLE, label=f"LTV_CHANNEL_{index}", cell=in_grid(column=3)),
        ],
        f"CHANNEL_{index}",
        f"channel{index}",
        "to_videos",
    )


def video(index: int) -> Element:
    """As in the feed of YouTube's own app: the picture as wide as the page, the title below it."""
    return card(
        f"GRD_Video_{index}",
        660,
        [16, 414, 16, "*", 48, 20],
        [16, "*", 16],
        [
            picture("IMG_Preview", layout(736, 414, "CENTER", "CENTER"), f"LTV_PREVIEW_{index}", cell=in_grid(1, 1)),
            text("TXT_Title", layout(margins=(12, 0, 12, 0)), TITLE, label=f"LTV_VIDEO_{index}", lines=True, cell=in_grid(3, 1)),
            text(
                "TXT_Detail",
                layout(down="CENTER", margins=(12, 0, 12, 0)),
                DETAIL,
                label=f"LTV_VIDEO_{index}_DETAIL",
                cell=in_grid(4, 1),
            ),
            tag("LTV_ON_TV", f"video{index}on", in_grid(4, 1)),
        ],
        f"VIDEO_{index}",
        f"video{index}",
        "to_player",
    )


def note(label: str, shown: str) -> Element:
    return text(
        "TXT_Note",
        layout(margins=(64, 0, 64, 0), down="CENTER"),
        DETAIL,
        label=label,
        align="CENTER",
        bindings=[shown_when(shown)],
        cell=in_grid(1),
    )


def channels_page() -> Element:
    rows = [
        action("Now", "LTV_ICON", "NOW", "ready", "to_player"),
        *(channel(index) for index in range(CHANNELS)),
        action("Link", "LTV_LINK_ICON", "LINK", "ready", "to_player"),
    ]
    return page(
        "Channels",
        ("exit_app", "LEFT"),
        heading(raw=NAME),
        [*scroller(rows, in_grid(1), 16), note("LTV_NOTE", "noted")],
        is_first=True,
    )


def videos_page() -> Element:
    rows = [video(index) for index in range(VIDEOS)]
    return page(
        "Videos",
        ("back", "LEFT_VIDEOS"),
        heading("LTV_HEADING"),
        [*scroller(rows, in_grid(1), 24), note("LTV_NOTE_VIDEOS", "notedvideos")],
    )


def button(word: str, cell: Element, shown: str, link: str | None = None) -> Element:
    """SHOWN is for what is in it: the game gives the focus to the first button of a page that it doesn't know as hidden."""
    rim = layout(160, 160, "CENTER", "CENTER")
    rims = [
        box(
            f"RECT_{state.split('.')[1]}",
            rim,
            bindings=[shown_when(state, up=2)],
            radius=80,
            style="NEWS_APP_ARTICLE_ADORNMENT_FOCUS",
        )
        for state in (HOVERED, FOCUSED)
    ]
    look = part(
        "rage__fwuiPanel",
        "PAN_Look",
        layout(),
        bindings=[shown_when(shown)],
        children=[picture("IMG_Button", layout(144, 144, "CENTER", "CENTER"), f"LTV_{word}"), *rims],
    )
    return part(
        "rage__fwuiPanel",
        f"PAN_Button_{word}",
        layout(168, 168, "CENTER", "CENTER"),
        behaviors=[focusable(), selectable(word, link)],
        bindings=[] if word == "MAIN" else [shown_when(shown)],
        cell=cell,
        children=[look],
    )


def player_page() -> Element:
    """What is on TV with its buttons, or how to link a real phone. The focus goes left and right in a row of
    buttons, and up and down from one row to another."""
    on, timed = [shown_when("casting")], [shown_when("timed")]
    left, middle, right, all_four = (
        {"column": 0, "columns": 2},
        {"column": 1, "columns": 2},
        {"column": 2, "columns": 2},
        {"columns": 4},
    )

    def button_row(name: str, row: int, *parts: Element) -> Element:
        cell = in_grid(row, **all_four)
        return grid(f"GRD_{name}_Buttons", layout(), ["*"], ["*"] * 4, parts, behaviors=[navigable()], cell=cell)

    def line(name: str, label: str, row: int, place: dict, across: str = "STRETCH", **more) -> Element:
        return text(name, layout(across=across, down="CENTER"), DETAIL, label=label, cell=in_grid(row, **place), **more)

    def bar(name: str, value: str, row: int, place: dict, fill: str, shown: str) -> Element:
        track = "COLOR_PHONE_OS_GRAY_MID"
        return meter(
            name, layout(height=12, down="CENTER"), value, fill=fill, track=track, shown=shown, cell=in_grid(row, **place)
        )

    player = grid(
        "GRD_Player",
        layout(margins=(48, 0, 48, 0)),
        [32, 432, 28, 146, 48, 40, 12, 44, 20, 176, 32, 2, 24, 48, 12, 168, "*"],
        ["*"] * 4,
        [
            picture(
                "IMG_Preview",
                layout(768, 432, "CENTER", "CENTER"),
                "LTV_PREVIEW_NOW",
                bindings=on,
                cell=in_grid(1, **all_four),
            ),
            text("TXT_Title", layout(), TITLE, label="LTV_NOW_TITLE", lines=True, cell=in_grid(3, **all_four)),
            line("TXT_Channel", "LTV_NOW_CHANNEL", 4, all_four),
            bar("MTR_Position", "position", 5, all_four, RED, "timed"),
            line("TXT_Position", "LTV_NOW_POSITION", 7, left, bindings=on),
            line("TXT_Length", "LTV_NOW_LENGTH", 7, right, "RIGHT", bindings=timed),
            button_row(
                "Play",
                9,
                button("MAIN", in_grid(0, 1), "casting"),
                button("JUMP_BACK", in_grid(0, 0), "timed"),
                button("JUMP_ON", in_grid(0, 2), "timed"),
                button("STOP", in_grid(0, 3), "casting", "back"),
            ),
            box("RECT_Line", layout(), style="PHONE_APP_DIVIDER", bindings=on, cell=in_grid(11, **all_four)),
            line("TXT_Volume", "LTV_VOLUME", 13, all_four, bindings=on),
            button_row(
                "Volume",
                15,
                button("QUIETER", in_grid(0, 0), "casting"),
                bar("MTR_Volume", "volume", 0, middle, "COLOR_PHONE_OS_GRAY_DARK", "casting"),
                button("LOUDER", in_grid(0, 3), "casting"),
            ),
        ],
        behaviors=[navigable()],
        bindings=[shown_when("player")],
        cell=in_grid(1),
    )
    return page("Player", ("back", "LEFT_PLAYER"), heading("LTV_NOW_HEADING"), [player, link_part()])


def link_part() -> Element:
    code = grid(
        "GRD_Code",
        layout(height=220, down="TOP"),
        ["*"],
        ["*"],
        [
            box("RECT_Code", layout(), style="PHONE_CARD_BACKGROUND", radius=24, cell=in_grid()),
            text(
                "TXT_Code",
                layout(across="CENTER", down="CENTER"),
                TITLE,
                label="LTV_CODE",
                align="CENTER",
                size=72,
                cell=in_grid(),
            ),
        ],
    )

    def lines(name: str, label: str, height: float, style: str = DETAIL) -> Element:
        return text(name, layout(height=height, down="TOP"), style, label=label, lines=True)

    return stack(
        "STACK_Link",
        layout(down="TOP", margins=(48, 48, 48, 0)),
        32,
        [
            lines("TXT_What", "LTV_LINK_WHAT", 210, TITLE),
            lines("TXT_How", "LTV_LINK_HOW", 200),
            code,
            lines("TXT_Good", "LTV_LINK_GOOD", 270),
            lines("TXT_Linked", "LTV_LINKED", 200, TITLE),
        ],
        bindings=[shown_when("linking")],
        cell=in_grid(1),
    )


def flow() -> Element:
    host = "MV_Phone.PAN_PhoneContainer.VB_PhoneScaler.PAN_PhoneContent.PAN_PhoneHost"

    def path(*steps: str) -> Element:
        return group("TargetPath", [group("pathElements", [words("Item", step) for step in steps])])

    def link(name: str, *steps: str, leaves: bool = False) -> Element:
        return Element("Item", {"key": name}, [path(*steps), *([words("LinkInfo", "LINK_TO_EXTERNAL")] if leaves else [])])

    def state(name: str, scene: str, links: list[Element], children: list[Element]) -> Element:
        still = group("TransitionModule", [Element("TryToHideOnSuspended", value=False)])
        shows = typed("State", "StateUIObjectStreamedSceneHost", words("ParentPath", host), still, words("SceneName", scene))
        item = group("Item", [words("ID", name), shows, group("LinkMap", links)])
        if children:
            item.children.append(group("Children", children))
        return item

    back = link("back", "^")
    player = state("player_screen", PLAYER_SCREEN, [back], [])
    videos = state(
        "videos_screen",
        VIDEOS_SCREEN,
        [back, link("to_player", "player_from_videos")],
        [state("player_from_videos", PLAYER_SCREEN, [back], [])],
    )
    channels = state(
        "app_texture_display_only_main",
        CHANNELS_SCREEN,
        [link("exit_app", "exit_app", leaves=True), link("to_videos", "videos_screen"), link("to_player", "player_screen")],
        [videos, player],
    )
    resources = [
        typed("Item", "UIObjectSceneStreamingDependencyResource", words("Name", name))
        for name in (CHANNELS_SCREEN, VIDEOS_SCREEN, PLAYER_SCREEN)
    ]
    loader = typed("State", "rage__StateResourceLoader", group("Resources", resources))
    root = [
        words("ID", "resource_loader"),
        loader,
        group("LinkMap", [link("next", "app_texture_display_only_main")]),
        group("Children", [channels]),
    ]
    entry = group("Item", [path("app_texture_display_only_main"), words("ID", "default")])
    return group(
        "rage__fwuiFlowBlock",
        [
            words("ID", "app_texture_display_only"),
            group("EntryPoints", [entry]),
            group("ExitPoints", [group("Item", [words("ID", "exit_app")])]),
            group("FlowRoot", root),
        ],
    )


def home_opener() -> Element:
    """What the home screen needs to open the app when its tile is chosen."""
    return typed(
        "Item",
        "uiScreenHotkeyBehavior",
        words("Name", "larptvOpen"),
        Element("Enabled", value=False),
        tells("OPENED"),
        follows("to_app_texture_display_only"),
        words("HintText", "IB_SELECT"),
        Element("HintVisible", value=False),
        words("Message", "rage__fwuiInputMessageAccept"),
    )


# By the words in the game's own file that tell which one it is.
SCREENS = {
    "SCRN_Texture_Display_Only_Main": channels_page,
    "SCRN_App_Sandbox_Main": videos_page,
    "SCRN_App_Sandbox_Another_Screen": player_page,
}
FLOWS = {FLOW: flow}
PARTS = {"kHomeOpener": home_opener, "kHomeOpenerWhen": lambda: bind("BehaviorSet.Behaviors.larptvOpen.Enabled", DATA + "focus")}


def pictures() -> list[str]:
    """The names of the pictures that the plugin gives, each once."""
    names: dict[str, None] = {}

    def look(element: Element) -> None:
        if element.name == "TiledTextureId" and element.word.startswith("LTV_"):
            names[element.word] = None
        for child in element.children:
            look(child)

    for build in SCREENS.values():
        look(build())
    return list(names)


def as_array(name: str, data: bytes) -> str:
    rows = [", ".join(str(byte) for byte in data[at : at + 40]) for at in range(0, len(data), 40)]
    return f"inline constexpr unsigned char {name}[] = {{\n    " + ",\n    ".join(rows) + "};\n"


def main() -> None:
    lines = [
        "// Made by layouts/phone_app.py.\n#pragma once\n\nnamespace screens {\n\n",
        f"constexpr int kChannels = {CHANNELS}, kVideos = {VIDEOS};\n",
        f'constexpr char kName[] = "{NAME}", kChannel[] = "{CHANNEL}";\n',
    ]
    entries = []
    for index, (marker, build) in enumerate(SCREENS.items()):
        data = write(build())
        lines.append(as_array(f"kScreen{index}", data))
        entries.append(f'{{"{marker}", kScreen{index}, sizeof kScreen{index}}}')
    lines.append(as_array("kFlow", write(flow())))
    lines += [as_array(name, write(build())) for name, build in PARTS.items()]
    lines.append("struct Screen {\n    const char* marker;\n    const unsigned char* bytes;\n    size_t size;\n};\n")
    lines.append("inline constexpr Screen kScreens[] = {" + ", ".join(entries) + "};\n")
    keys = ", ".join(f'{{"{name.removeprefix("LTV_")}", 0x{name64(name):016X}ull}}' for name in pictures())
    lines.append("struct PictureKey {\n    const char* name;\n    unsigned long long key;\n};\n")
    lines.append(f"inline constexpr PictureKey kPictures[] = {{{keys}}};\n\n}}  // namespace screens\n")
    Path(sys.argv[1]).write_text("".join(lines))


if __name__ == "__main__":
    main()
