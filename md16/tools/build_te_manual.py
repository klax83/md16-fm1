#!/usr/bin/env python3
"""
Generates the Teenage Engineering-style MD-16 v3 Visual Field Guide (HTML + PDF)
with exact M-VAVE FM-1 vector hardware diagrams, highlighted control callouts,
and big colorful button + button combo cards.
"""
import html
import pathlib

# Exact M-VAVE FM-1 physical faceplate geometry (from fm1_open/sdk/Simulator.js)
ENCODERS = [
    ("MASTER",    105, 100),
    ("SELECT",    215, 100),
    ("PRESETS",   105, 205),
    ("ALGORITHM", 215, 205),
    ("KNOB 1",    610, 100),
    ("KNOB 2",    714, 100),
    ("KNOB 3",    818, 100),
    ("KNOB 4",    922, 100),
]

BUTTONS = [
    ("OCT -",  60, 258, 90, 34),
    ("OCT +", 170, 258, 90, 34),
    ("FX",    582, 174, 54, 48),
    ("SEL",   645, 174, 54, 48),
    ("ENV",   708, 174, 54, 48),
    ("LFO",   771, 174, 54, 48),
    ("EDIT",  834, 174, 54, 48),
    ("GLO",   897, 174, 54, 48),
    ("HOME",  582, 236, 54, 48),
    ("SAVE",  645, 236, 54, 48),
    ("ARP",   708, 236, 54, 48),
    ("SEQ",   771, 236, 54, 48),
    ("PLAY",  834, 236, 54, 48),
    ("REC",   897, 236, 54, 48),
]

# 27-key layout: 16 white keys (01..16) + 11 black keys
WHITE_KEYS = [f"{i:02d}" for i in range(1, 17)]
# Black keys sit between specific white-key boundaries (1-indexed left boundary)
BLACK_KEYS = [
    ("OP1",    1),
    ("OP2",    2),
    ("OP3",    3),
    ("OP4",    5),
    ("OP5",    6),
    ("OP6",    8),
    ("PITCH",  9),
    ("GLOBAL", 10),
    ("MONO",   12),
    ("POLY",   13),
    ("F#5",    15),
]

TE_COLORS = {
    "orange": "#FF5500",
    "blue":   "#0077CC",
    "green":  "#00A651",
    "red":    "#E52521",
    "yellow": "#FFB800",
    "purple": "#7C3AED",
    "ink":    "#111111",
}


def render_fm1_svg(
    highlights=None,
    screen_mode="PADS",
    screen_bpm="144.5",
    screen_pat="A01",
    screen_kit="K01 FLIM",
    screen_trk="01 TRX-BD",
    screen_page="SYN A-D",
    knobs=("PTCH", "42", "DEC", "68", "SWP", "76", "CLCK", "40"),
    caption="",
):
    """
    Render a crisp vector M-VAVE FM-1 faceplate SVG (1000x560 viewBox)
    with specific controls highlighted in Teenage Engineering accent colors.
    highlights: dict mapping control label -> color key ('orange','blue','green','red','yellow','purple')
                Special keys: 'WHITE_ALL', 'WHITE_1_4', 'BLACK_ALL'
    """
    hl = highlights or {}
    parts = [
        '<figure class="hw-diagram">',
        '<svg viewBox="0 0 1000 545" xmlns="http://www.w3.org/2000/svg" role="img">',
        # Chassis body (TE warm industrial silver-grey)
        '<rect x="12" y="10" width="976" height="525" rx="22" fill="#E6E4DE" stroke="#111111" stroke-width="3"/>',
        '<rect x="20" y="18" width="960" height="509" rx="16" fill="#ECEAE4" stroke="#C5C2B8" stroke-width="1.5"/>',
        # Corner screws
        '<circle cx="34" cy="32" r="5" fill="#B5B2A8" stroke="#111" stroke-width="1.2"/>',
        '<circle cx="966" cy="32" r="5" fill="#B5B2A8" stroke="#111" stroke-width="1.2"/>',
        '<circle cx="34" cy="513" r="5" fill="#B5B2A8" stroke="#111" stroke-width="1.2"/>',
        '<circle cx="966" cy="513" r="5" fill="#B5B2A8" stroke="#111" stroke-width="1.2"/>',
        # Brand header
        '<text x="56" y="42" font-family="Inter,Helvetica,Arial,sans-serif" font-weight="900" font-size="14" letter-spacing="2.5" fill="#111">M-VAVE FM-1 // MD-16 v3</text>',
        '<text x="944" y="42" text-anchor="end" font-family="JetBrains Mono,monospace" font-weight="700" font-size="11" letter-spacing="1.5" fill="#666">SPS-1 UW+ MKII // X.11</text>',
    ]

    # 240x240 Big & Bold Elektron Amber-Orange LCD Screen (center-left bezel)
    sx, sy, sw, sh = 294, 52, 246, 246
    parts.append(f'<rect x="{sx-8}" y="{sy-8}" width="{sw+16}" height="{sh+16}" rx="10" fill="#181818" stroke="#111" stroke-width="2"/>')
    parts.append(f'<rect x="{sx}" y="{sy}" width="{sw}" height="{sh}" rx="4" fill="#FFB400"/>')
    # Inverted jet-black header bar
    parts.append(f'<rect x="{sx}" y="{sy}" width="{sw}" height="28" fill="#111111"/>')
    parts.append(f'<text x="{sx+6}" y="{sy+19}" font-family="JetBrains Mono,monospace" font-weight="800" font-size="11.5" fill="#FFB400">&gt;{html.escape(screen_bpm)} {html.escape(screen_pat)}</text>')
    parts.append(f'<text x="{sx+108}" y="{sy+18}" font-family="JetBrains Mono,monospace" font-weight="700" font-size="9.5" fill="#FFE000">{html.escape(screen_kit)}</text>')
    parts.append(f'<rect x="{sx+182}" y="{sy+4}" width="58" height="20" rx="3" fill="#FFB400"/>')
    parts.append(f'<text x="{sx+211}" y="{sy+18}" text-anchor="middle" font-family="JetBrains Mono,monospace" font-weight="900" font-size="11" fill="#111">{html.escape(screen_mode)}</text>')
    # Zone 2: Track + Page pill
    parts.append(f'<text x="{sx+6}" y="{sy+49}" font-family="JetBrains Mono,monospace" font-weight="900" font-size="14" fill="#111">{html.escape(screen_trk)}</text>')
    parts.append(f'<rect x="{sx+136}" y="{sy+32}" width="104" height="22" rx="3" fill="#111"/>')
    parts.append(f'<text x="{sx+188}" y="{sy+48}" text-anchor="middle" font-family="JetBrains Mono,monospace" font-weight="900" font-size="13" fill="#FFE000">{html.escape(screen_page)}</text>')
    parts.append(f'<line x1="{sx}" y1="{sy+56}" x2="{sx+sw}" y2="{sy+56}" stroke="#111" stroke-width="2"/>')
    # Zone 3: 4 Huge Knob Cards in 2x2 grid
    k_coords = [(sx+5, sy+61), (sx+125, sy+61), (sx+5, sy+118), (sx+125, sy+118)]
    for idx, (kx, ky) in enumerate(k_coords):
        kname = knobs[idx*2]
        kval = knobs[idx*2+1]
        parts.append(f'<rect x="{kx}" y="{ky}" width="116" height="53" rx="4" fill="#FFC820" stroke="#111" stroke-width="2"/>')
        parts.append(f'<rect x="{kx+4}" y="{ky+5}" width="13" height="15" fill="#111"/>')
        parts.append(f'<text x="{kx+10.5}" y="{ky+16}" text-anchor="middle" font-family="JetBrains Mono,monospace" font-weight="900" font-size="10" fill="#FFB400">{idx+1}</text>')
        parts.append(f'<text x="{kx+21}" y="{ky+17}" font-family="JetBrains Mono,monospace" font-weight="900" font-size="12" fill="#111">{html.escape(kname)}</text>')
        parts.append(f'<text x="{kx+111}" y="{ky+17}" text-anchor="end" font-family="JetBrains Mono,monospace" font-weight="900" font-size="12" fill="#111">{html.escape(kval)}</text>')
        parts.append(f'<rect x="{kx+6}" y="{ky+28}" width="104" height="17" fill="#FFB400" stroke="#111" stroke-width="2"/>')
        try:
            pct = max(0.08, min(1.0, int(kval) / 127.0))
        except ValueError:
            pct = 0.55
        parts.append(f'<rect x="{kx+10}" y="{ky+32}" width="{int(96*pct)}" height="9" fill="#111"/>')
    # Zone 4: 16 chunky step pads
    for st in range(16):
        px = sx + 5 + st * 14 + (st // 4) * 3
        active = st in (0, 3, 6, 8, 10, 14)
        fill = "#FFE000" if st == 0 else ("#111" if active else "#FFC820")
        parts.append(f'<rect x="{px}" y="{sy+185}" width="11" height="22" fill="{fill}" stroke="#111" stroke-width="1.3"/>')
    # Zone 5: Footer VU + Scope
    parts.append(f'<line x1="{sx}" y1="{sy+214}" x2="{sx+sw}" y2="{sy+214}" stroke="#111" stroke-width="2"/>')
    for t in range(16):
        vh = 14 if t in (0, 1, 8, 12) else 6
        parts.append(f'<rect x="{sx+5+t*7}" y="{sy+236-vh}" width="5" height="{vh}" fill="#111"/>')
    parts.append(f'<rect x="{sx+126}" y="{sy+220}" width="70" height="18" fill="#FFC820" stroke="#111" stroke-width="1.2"/>')
    parts.append(f'<polyline points="{sx+128},{sy+229} {sx+138},{sy+223} {sx+148},{sy+235} {sx+160},{sy+224} {sx+172},{sy+233} {sx+184},{sy+226} {sx+194},{sy+229}" fill="none" stroke="#111" stroke-width="1.8"/>')
    parts.append(f'<text x="{sx+202}" y="{sy+234}" font-family="JetBrains Mono,monospace" font-weight="900" font-size="11" fill="#111">B:A</text>')

    # 8 Encoders / Knobs
    default_knob_ring = {
        "KNOB 1": "#0077CC",
        "KNOB 2": "#FF5500",
        "KNOB 3": "#888888",
        "KNOB 4": "#00A651",
    }
    for label, cx, cy in ENCODERS:
        is_hl = label in hl
        col = TE_COLORS.get(hl.get(label, ""), default_knob_ring.get(label, "#333333"))
        if is_hl:
            parts.append(f'<circle cx="{cx}" cy="{cy}" r="31" fill="{col}" fill-opacity="0.20" stroke="{col}" stroke-width="3" stroke-dasharray="5 3"/>')
        parts.append(f'<circle cx="{cx}" cy="{cy}" r="24" fill="{col if is_hl else "#232527"}" stroke="#111" stroke-width="2.5"/>')
        parts.append(f'<circle cx="{cx}" cy="{cy}" r="17" fill="#323538" stroke="{col}" stroke-width="{3 if is_hl else 1.5}"/>')
        parts.append(f'<line x1="{cx}" y1="{cy-15}" x2="{cx}" y2="{cy-5}" stroke="#FFF" stroke-width="3" stroke-linecap="round"/>')
        lbl_col = col if is_hl else "#111"
        parts.append(f'<text x="{cx}" y="{cy-37}" text-anchor="middle" font-family="Inter,Helvetica,sans-serif" font-weight="900" font-size="11" letter-spacing="0.6" fill="{lbl_col}">{html.escape(label)}</text>')

    # 14 Panel Buttons
    for label, bx, by, bw, bh in BUTTONS:
        is_hl = label in hl
        col = TE_COLORS.get(hl.get(label, ""), "#FFFFFF")
        if is_hl:
            parts.append(f'<rect x="{bx-5}" y="{by-5}" width="{bw+10}" height="{bh+10}" rx="10" fill="{col}" fill-opacity="0.22" stroke="{col}" stroke-width="3"/>')
        btn_fill = col if is_hl else "#F8F7F4"
        txt_fill = "#FFFFFF" if (is_hl and hl.get(label) != "yellow") else "#111111"
        if label == "GLO" and not is_hl:
            btn_fill = "#FFF1E6"
        elif label == "PLAY" and not is_hl:
            btn_fill = "#E9F8EF"
        elif label == "REC" and not is_hl:
            btn_fill = "#FDECEC"
        parts.append(f'<rect x="{bx}" y="{by}" width="{bw}" height="{bh}" rx="7" fill="{btn_fill}" stroke="#111" stroke-width="2"/>')
        # LED dot
        led_col = "#FFE000" if is_hl else "#FF8800"
        parts.append(f'<circle cx="{bx+bw-8}" cy="{by+8}" r="3" fill="{led_col}" stroke="#111" stroke-width="0.8"/>')
        parts.append(f'<text x="{bx+bw/2}" y="{by+bh/2+4}" text-anchor="middle" font-family="Inter,Helvetica,sans-serif" font-weight="900" font-size="11" fill="{txt_fill}">{html.escape(label)}</text>')

    # 27-Key Silicone Keyboard (bottom rail, y=332..502)
    kx0, ky0, kw_tot, kh_tot = 46, 332, 908, 170
    parts.append(f'<rect x="{kx0-6}" y="{ky0-6}" width="{kw_tot+12}" height="{kh_tot+12}" rx="10" fill="#1E2022" stroke="#111" stroke-width="2"/>')
    ww = kw_tot / 16.0
    for idx, wlbl in enumerate(WHITE_KEYS):
        wx = kx0 + idx * ww
        is_hl = (
            wlbl in hl
            or "WHITE_ALL" in hl
            or ("WHITE_1_4" in hl and idx < 4)
        )
        col_key = hl.get(wlbl) or (hl.get("WHITE_1_4") if idx < 4 else None) or hl.get("WHITE_ALL")
        col = TE_COLORS.get(col_key, "#FF5500") if is_hl else "#F7F6F2"
        txt_c = "#FFF" if (is_hl and col_key != "yellow") else "#111"
        parts.append(f'<rect x="{wx+2:.1f}" y="{ky0+2}" width="{ww-4:.1f}" height="{kh_tot-4}" rx="5" fill="{col}" stroke="#111" stroke-width="1.8"/>')
        parts.append(f'<text x="{wx+ww/2:.1f}" y="{ky0+kh_tot-16}" text-anchor="middle" font-family="JetBrains Mono,monospace" font-weight="900" font-size="13" fill="{txt_c}">{wlbl}</text>')

    # 11 Black Keys
    bw_key = ww * 0.64
    bh_key = kh_tot * 0.56
    for blbl, boundary in BLACK_KEYS:
        bx = kx0 + boundary * ww - bw_key / 2.0
        is_hl = (blbl in hl) or ("BLACK_ALL" in hl)
        col_key = hl.get(blbl) or hl.get("BLACK_ALL")
        col = TE_COLORS.get(col_key, "#FF5500") if is_hl else "#232527"
        txt_c = "#111" if (is_hl and col_key == "yellow") else "#FFFFFF"
        if is_hl:
            parts.append(f'<rect x="{bx-3:.1f}" y="{ky0-1}" width="{bw_key+6:.1f}" height="{bh_key+6:.1f}" rx="6" fill="none" stroke="{col}" stroke-width="3"/>')
        parts.append(f'<rect x="{bx:.1f}" y="{ky0+2}" width="{bw_key:.1f}" height="{bh_key:.1f}" rx="4" fill="{col}" stroke="#000" stroke-width="1.8"/>')
        fsize = "8.5" if len(blbl) > 4 else "10"
        parts.append(f'<text x="{bx+bw_key/2:.1f}" y="{ky0+bh_key-12:.1f}" text-anchor="middle" font-family="Inter,Helvetica,sans-serif" font-weight="900" font-size="{fsize}" fill="{txt_c}">{html.escape(blbl)}</text>')

    parts.append("</svg>")
    if caption:
        parts.append(f'<figcaption>{html.escape(caption)}</figcaption>')
    parts.append("</figure>")
    return "\n".join(parts)


def pill(label, style="btn"):
    return f'<span class="te-key te-{style}">{html.escape(label)}</span>'


def combo_card(keys_html, title, what, how, accent="orange"):
    return f"""
    <div class="combo-card accent-{accent}">
      <div class="combo-keys">{keys_html}</div>
      <div class="combo-body">
        <div class="combo-title">{title}</div>
        <div class="combo-what"><strong>DOES //</strong> {what}</div>
        <div class="combo-how"><strong>HOW //</strong> {how}</div>
      </div>
    </div>
    """


def build_html():
    PLUS = '<span class="te-plus">+</span>'
    ARROW = '<span class="te-arrow">&rarr;</span>'

    # Diagrams per chapter
    svg_cover = render_fm1_svg(
        highlights={"GLO": "orange", "KNOB 1": "blue", "KNOB 2": "orange", "KNOB 3": "yellow", "KNOB 4": "green", "PLAY": "green", "REC": "red"},
        screen_mode="PADS", screen_bpm="144.5", screen_pat="A01", screen_kit="K01 FLIM",
        screen_trk="01 TRX-BD", screen_page="SYN A-D",
        knobs=("PTCH", "38", "DEC", "44", "SWP", "66", "CLCK", "34"),
        caption="M-VAVE FM-1 RUNNING MD-16 v3 // BIG & BOLD 4-KNOB ELEKTRON LCD + EXACT SILKSCREEN CONTROLS"
    )

    svg_play = render_fm1_svg(
        highlights={"PLAY": "green", "REC": "red", "GLO": "orange", "ARP": "purple", "OCT -": "blue", "OCT +": "blue", "WHITE_ALL": "yellow"},
        screen_mode="STEP", screen_bpm="144.5", screen_pat="A01", screen_kit="K01 FLIM",
        screen_trk="01 TRX-BD", screen_page="SYN A-D",
        knobs=("PTCH", "38", "DEC", "44", "SWP", "66", "CLCK", "34"),
        caption="PLAY & RECORD ZONE // TAP REC TO CYCLE PADS -> STEP -> POLY // SWIPE KEYS 01-16 TO PAINT BEATS"
    )

    svg_sound = render_fm1_svg(
        highlights={"SEL": "yellow", "ENV": "orange", "LFO": "blue", "FX": "green", "ALGORITHM": "purple", "EDIT": "purple", "KNOB 1": "blue", "KNOB 2": "orange", "KNOB 3": "yellow", "KNOB 4": "green", "GLO": "orange"},
        screen_mode="PADS", screen_bpm="144.5", screen_pat="A01", screen_kit="K01 FLIM",
        screen_trk="13 NFX-UC", screen_page="SYN A-D",
        knobs=("PTCH", "66", "DEC", "88", "CHRD", "105", "DETN", "64"),
        caption="SOUND DESIGN ZONE // RE-TAP SEL / ENV / LFO / FX TO FLIP TOP A-D <-> BOT E-H // TURN ALGORITHM FOR 23 ENGINES"
    )

    svg_plock = render_fm1_svg(
        highlights={"01": "red", "05": "red", "09": "red", "13": "red", "KNOB 1": "blue", "KNOB 2": "orange", "KNOB 3": "yellow", "KNOB 4": "green", "SELECT": "purple", "PRESETS": "purple", "SEL": "yellow", "OCT -": "blue", "OCT +": "blue"},
        screen_mode="STEP", screen_bpm="144.5", screen_pat="A01", screen_kit="K01 FLIM",
        screen_trk="02 TRX-SD", screen_page="SYN E-H",
        knobs=("RTRG", "x4", "RTIM", "2T", "FLTF", "64", "SEND", "24"),
        caption="P-LOCK & RETRIG ZONE // HOLD ANY 01-16 STEP(S) + TURN KNOB 1-4, SELECT (RTRG), PRESETS (COND), OR OCT (MICRO-TIME)"
    )

    svg_kits = render_fm1_svg(
        highlights={"GLO": "orange", "ENV": "orange", "HOME": "green", "ALGORITHM": "purple", "SAVE": "blue", "OP1": "red", "OP2": "yellow", "F#5": "green"},
        screen_mode="ALL!", screen_bpm="144.5", screen_pat="A01", screen_kit="K02 909 ",
        screen_trk="01 TRX-BD", screen_page="FX  A-D",
        knobs=("DIST", "42", "DECM", "18", "FLTF", "52", "SEND", "32"),
        caption="KITS & LIVE PERFORMANCE ZONE // GLO+ENV OR HOME+ALGORITHM FOR 16 KITS // GLO+KNOB 1-4 = CTRL-ALL // GLO+HOME = SNAP BACK"
    )

    svg_song = render_fm1_svg(
        highlights={"SEQ": "blue", "GLO": "orange", "SELECT": "purple", "OP3": "yellow", "OP4": "yellow", "OP5": "yellow", "OP6": "yellow", "PITCH": "green", "GLOBAL": "green", "MONO": "red", "WHITE_1_4": "blue"},
        screen_mode="PAT ", screen_bpm="144.5", screen_pat="A02", screen_kit="K01 FLIM",
        screen_trk="01 TRX-BD", screen_page="SYN A-D",
        knobs=("PTCH", "38", "DEC", "44", "SWP", "66", "CLCK", "34"),
        caption="PATTERNS, CHAINS & SONG MODE // TAP SEQ FOR PATTERNS // GLO+SEQ FOR SONG MODE // OP3-OP6 FOR 64-STEP PAGES"
    )

    svg_uw = render_fm1_svg(
        highlights={"ALGORITHM": "purple", "KNOB 1": "blue", "KNOB 2": "orange", "KNOB 3": "yellow", "KNOB 4": "green", "15": "red", "16": "green"},
        screen_mode="PADS", screen_bpm="144.5", screen_pat="A01", screen_kit="K01 FLIM",
        screen_trk="16 RAM-PL", screen_page="SYN A-D",
        knobs=("PTCH", "64", "DEC", "96", "STRT", "96", "END ", "24"),
        caption="UW+ LIVE SAMPLING ZONE // DIAL RAM-RC ON TRK 15 TO SAMPLE MASTER BUS // DIAL RAM-PL ON TRK 16 & SET STRT > END FOR AUTO-REVERSE"
    )

    sections = f"""
    <!-- COVER PAGE -->
    <section class="cover-page">
      <div class="te-topbar">
        <span>TEENAGE ENGINEERING-INSPIRED EDITION</span>
        <span>MD-16 v3 // SPS-1 UW+ MKII + X.11</span>
        <span>M-VAVE FM-1</span>
      </div>
      <div class="cover-hero">
        <div class="cover-tag">FIELD GUIDE // HARDWARE MANUAL</div>
        <h1>MD-16 <span>v3</span></h1>
        <p class="cover-sub">16-track algorithmic drum computer, SPS-1 UW+ MKII live slicer &amp; 6-voice polyphonic synth — mapped 1-to-1 to every printed knob, button, and key on your M-VAVE FM-1.</p>
        <div class="te-swatches">
          <span class="sw sw-blue">KNOB 1 // BLUE</span>
          <span class="sw sw-orange">KNOB 2 &amp; GLO // ORANGE</span>
          <span class="sw sw-yellow">KNOB 3 // GOLD</span>
          <span class="sw sw-green">KNOB 4 &amp; PLAY // GREEN</span>
          <span class="sw sw-red">REC &amp; P-LOCK // RED</span>
        </div>
      </div>
      {svg_cover}
      <div class="te-callout">
        <strong>BACKLIT PANEL RULE //</strong> All <strong>14 menu buttons stay lit ON</strong> so every printed label stays readable in the dark. Whichever page or mode is <strong>currently active turns OFF</strong> so you spot it instantly.
      </div>
    </section>

    <!-- CHAPTER 01: PLAY, SWIPE-STEP & POLY -->
    <section class="chapter">
      <div class="ch-head"><span class="ch-num">01</span><h2>PLAY, SWIPE-STEP &amp; 6-VOICE POLY</h2></div>
      <p class="ch-lead">Start grooving in 5 seconds. Your 16 white keys (<code>01</code>–<code>16</code>) transform depending on your play mode — tap <strong>REC</strong> to cycle between live drums, polyphonic swipe sequencing, and 6-voice chord playing.</p>
      {svg_play}
      <div class="combo-grid">
        {combo_card(
            pill("PLAY", "green"),
            "START / STOP GROOVE",
            "Starts or stops the 64-step sequencer (boots pre-loaded with Aphex Twin — \"Flim\" at 144.5 BPM).",
            "Turn <strong>MASTER</strong> up, tap <strong>PLAY</strong>. Turn <strong>PRESETS</strong> anytime to change BPM (hold <strong>GLO</strong> + <strong>PRESETS</strong> for fine 0.1 BPM).",
            "green"
        )}
        {combo_card(
            pill("REC", "red"),
            "CYCLE MODE: PADS → STEP → POLY",
            "Switches the 27-key keyboard between 16-pad live drumming, 16-step grid painting, and 6-voice chromatic chords.",
            "Tap <strong>REC</strong> once for <strong>STEP</strong> mode, then <strong>swipe your finger across keys 01–16</strong> to fill or clear every step polyphonically!",
            "red"
        )}
        {combo_card(
            pill("GLO", "orange") + PLUS + pill("REC", "red"),
            "LIVE RECORD OVERDUB (LREC)",
            "Records your live drum pad taps straight into the running pattern in real time.",
            "While playing, press <strong>GLO + REC</strong> (header turns red <code>LREC</code>), tap keys <strong>01–16</strong> in rhythm, and press <strong>GLO + REC</strong> again to exit.",
            "red"
        )}
        {combo_card(
            pill("GLO", "orange") + PLUS + pill("ARP", "purple"),
            "INSTANT 6-VOICE POLY SYNTH",
            "Jumps straight into 12-TET 6-voice polyphonic chord mode across all 27 white + black keys.",
            "Select Track 13 (<code>GND-SN</code> or <code>NFX-UC</code>), hit <strong>GLO + ARP</strong>, and play full chords! Use <strong>OCT -</strong> / <strong>OCT +</strong> to shift ±2 octaves.",
            "purple"
        )}
        {combo_card(
            pill("GLO", "orange") + PLUS + pill("01..16", "wkey"),
            "INSTANT TRACK SELECT (ANY MODE)",
            "Selects Tracks 01–16 silently without triggering a sound or leaving your current mode.",
            "Hold <strong>GLO</strong> and tap any white key <strong>01–16</strong> (or simply turn the <strong>SELECT</strong> knob anytime).",
            "orange"
        )}
        {combo_card(
            pill("GLO", "orange") + PLUS + pill("PLAY", "green"),
            "X.11 FILL CONDITION TRIGGER",
            "Fires every step tagged with a <code>FILL</code> conditional trigger while held.",
            "Hold <strong>GLO + PLAY</strong> during the last bar of a phrase to unleash drum fills and risers!",
            "green"
        )}
      </div>
    </section>

    <!-- CHAPTER 02: SOUND DESIGN & 4-KNOB PAGES -->
    <section class="chapter">
      <div class="ch-head"><span class="ch-num">02</span><h2>SOUND DESIGN &amp; 4-KNOB PAGES</h2></div>
      <p class="ch-lead">The Big &amp; Bold LCD shows the <strong>4 active parameters</strong> mapped directly to <strong>KNOB 1–4</strong>. Each of the 4 page buttons holds two banks of 4 knobs (<strong>TOP A–D</strong> and <strong>BOT E–H</strong>) — just <strong>re-tap the active page button</strong> to flip!</p>
      {svg_sound}
      <div class="combo-grid">
        {combo_card(
            pill("ALGORITHM", "knob-purple") + ' <span class="te-or">OR</span> ' + pill("EDIT", "btn"),
            "BROWSE ALL 23 LIVE ENGINES",
            "Cycles the active track through TRX (8), EFM (5), PI (2), GND (3), E12, UW RAM-RC/PL, and X.11 NFX-UC &amp; BCTR.",
            "Turn <strong>ALGORITHM</strong> left or right while playing — each engine auditions immediately with zero audio glitch.",
            "purple"
        )}
        {combo_card(
            pill("SEL", "page") + ARROW + pill("SEL", "page"),
            "SYNTHESIS PAGE (TOP A-D ↔ BOT E-H)",
            "<strong>TOP A-D:</strong> Machine synthesis (PTCH, DEC, MOD/SWP/CHRD, TONE). <strong>BOT E-H:</strong> E:RTRG, F:RTIM, G:FLTF, H:SEND.",
            "Tap <strong>SEL</strong> once for core synth tone; re-tap <strong>SEL</strong> to flip to Retrigs &amp; quick filter/send!",
            "yellow"
        )}
        {combo_card(
            pill("ENV", "page") + ARROW + pill("ENV", "page"),
            "TRACK FX PAGE (DIST, DECM, FILTER, EQ, AM)",
            "<strong>TOP A-D:</strong> DIST (48×), DECM (64×), FLTF (LPF/HPF), SEND. <strong>BOT E-H:</strong> FLTW (Q 24), EQ-F, EQ-G, AM-D.",
            "Re-tap <strong>ENV</strong> for resonance, EQ, and Ring-Mod. Hold <strong>GLO + KNOB 4</strong> on BOT row to tune <strong>AM Ring-Mod Frequency</strong>!",
            "orange"
        )}
        {combo_card(
            pill("LFO", "page") + ARROW + pill("LFO", "page"),
            "ROUTING &amp; CROSS-TRACK LFO PAGE",
            "<strong>TOP A-D:</strong> VOL, PAN, LSPD, LDPT. <strong>BOT E-H:</strong> LDST (target), LWAV (6 shapes), SPLT (Echo/Reverb), CHOK (choke).",
            "Re-tap <strong>LFO</strong>, hold <strong>GLO + KNOB 1</strong> to route this LFO to <strong>ANY other track (T01–T16)</strong>! Press <strong>GLO + LFO</strong> for FREE/TRIG/HOLD.",
            "blue"
        )}
        {combo_card(
            pill("FX", "page") + ARROW + pill("FX", "page"),
            "STEREO MASTER FX (ECHO, RBOX, DYNAMIX)",
            "<strong>TOP A-D:</strong> ETIM, E-FB (1.35× dub!), RDEC, RLEV. <strong>BOT E-H:</strong> EFLT, ELVL, DTHR, DCMP (16:1).",
            "Hold <strong>GLO + KNOB 1–4</strong> on the <strong>FX</strong> page for the 4 hidden Master controls: <strong>EQ Low Shelf, EQ High Shelf, RBOX Gate, Dynamix Makeup</strong>!",
            "green"
        )}
        {combo_card(
            pill("GLO", "orange") + PLUS + pill("SELECT", "knob-purple"),
            "QUICK ROW FLIP (TOP A-D ↔ BOT E-H)",
            "Flips between the TOP and BOT 4-knob banks with your left hand without moving off the encoders.",
            "Hold <strong>GLO</strong> and nudge <strong>SELECT</strong> (or <strong>ALGORITHM</strong>) one click in either direction.",
            "orange"
        )}
      </div>
    </section>

    <!-- CHAPTER 03: P-LOCKS, RETRIGS & MICRO-TIMING -->
    <section class="chapter">
      <div class="ch-head"><span class="ch-num">03</span><h2>P-LOCKS, RETRIGS &amp; CONDITIONAL TRIGS</h2></div>
      <p class="ch-lead">Every single step in a 64-step pattern can have its own unique pitch, filter, distortion, snare-roll retrig, probability, and micro-timing offset — backed by a <strong>4,096-node P-Lock pool</strong>.</p>
      {svg_plock}
      <div class="combo-grid">
        {combo_card(
            pill("HOLD 01..16", "wkey") + PLUS + pill("KNOB 1..4", "knob-blue"),
            "MULTI-STEP PARAMETER LOCKS",
            "Locks any synth, FX, LFO, or Retrig knob to one or multiple held steps at once.",
            "In <strong>STEP</strong> mode, hold one (or several!) white keys <strong>01–16</strong> and twist <strong>KNOB 1–4</strong>. Cards flash red and a red dot appears under each locked step!",
            "red"
        )}
        {combo_card(
            pill("SEL", "page") + ' (BOT) ' + PLUS + pill("KNOB 1 / 2", "knob-blue"),
            "TRACK &amp; STEP RETRIGS (RTRG / RTIM)",
            "<code>E:RTRG</code> sets roll count (<code>OFF</code>, <code>x2</code>..<code>x16</code>); <code>F:RTIM</code> sets speed (<code>1T</code>..<code>16T</code>).",
            "Works three ways: dial globally on the track, play live on drum pads, or <strong>hold any step + turn KNOB 1/2</strong> for instant IDM breakbeat snare rolls!",
            "blue"
        )}
        {combo_card(
            pill("HOLD STEP", "wkey") + PLUS + pill("SELECT", "knob-purple") + ' / ' + pill("PRESETS", "knob-purple"),
            "FAST STEP RETRIG &amp; CONDITION SHORTCUT",
            "<strong>SELECT</strong> dials per-step Retrigs (<code>0–15</code>); <strong>PRESETS</strong> dials X.11 Conditional Trigs (<code>0–11</code>: Prob, FILL, 1:2..4:4).",
            "Hold any step key <strong>01–16</strong> and turn <strong>SELECT</strong> or <strong>PRESETS</strong> — watch the live red status bar show <code>RTG</code> &amp; <code>CND</code>!",
            "purple"
        )}
        {combo_card(
            pill("HOLD STEP", "wkey") + PLUS + pill("OCT - / +", "btn"),
            "PER-STEP MICRO-TIMING (-24..+24)",
            "Nudges an individual step slightly early or late off the grid for human pocket &amp; J Dilla swing.",
            "Hold any step key <strong>01–16</strong> and tap <strong>OCT -</strong> (earlier) or <strong>OCT +</strong> (later).",
            "blue"
        )}
        {combo_card(
            pill("HOLD REC", "red") + PLUS + pill("OCT - / +", "btn"),
            "ROTATE TRACK STEPS LEFT / RIGHT",
            "Shifts the active track's entire pattern (trigs, accents, slides, AND P-Locks) by ±1 step.",
            "Hold <strong>REC</strong> and tap <strong>OCT -</strong> or <strong>OCT +</strong> while the beat plays to discover instant syncopated grooves!",
            "red"
        )}
        {combo_card(
            pill("GLO", "orange") + PLUS + pill("FX", "page"),
            "ACCENT / SLIDE / SWING GRIDS",
            "Cycles the 16-step grid between <code>TRIGS → ACCENT → SLIDE → SWING</code>.",
            "Press <strong>GLO + FX</strong> to paint accented hits, smooth parameter slides between P-Locks, or custom swung steps (<strong>GLO + PRESETS</strong> sets 50–80% swing).",
            "green"
        )}
      </div>
    </section>

    <!-- CHAPTER 04: KITS, PERFORMANCE & CONTROL-ALL -->
    <section class="chapter">
      <div class="ch-head"><span class="ch-num">04</span><h2>KITS, PERFORMANCE &amp; CONTROL-ALL</h2></div>
      <p class="ch-lead">64 complete Kits across 4 CRC32 Flash Banks (<strong>8 Factory Kits</strong> <code>K01–K08</code> + <strong>8 User Kits</strong> <code>K09–K16</code> per bank). Morph all 16 tracks at once, then snap right back on the downbeat.</p>
      {svg_kits}
      <div class="combo-grid">
        {combo_card(
            pill("GLO", "orange") + PLUS + pill("ENV", "page") + ' <span class="te-or">OR</span> ' + pill("HOME", "btn") + PLUS + pill("ALGORITHM", "knob-purple"),
            "SWITCH COMPLETE KITS LIVE (K01–K16)",
            "Auditions complete 16-track kits while your pattern keeps grooving with zero interruption.",
            "Tap <strong>GLO + ENV</strong> to step forward through kits, or <strong>hold HOME + turn ALGORITHM</strong> to scroll forward/backward through all 16 kits!",
            "orange"
        )}
        {combo_card(
            pill("GLO", "orange") + PLUS + pill("KNOB 1..4", "knob-orange"),
            "CONTROL-ALL (LIVE 16-TRACK MORPH)",
            "Tweaks the same parameter across all 16 tracks simultaneously (while respecting P-Lock islands!).",
            "Hold <strong>GLO</strong> and sweep <strong>KNOB 1–4</strong> (e.g., filter cutoff or decay across the whole kit), or tap <strong>ARP</strong> to latch Control-All hands-free.",
            "red"
        )}
        {combo_card(
            pill("GLO", "orange") + PLUS + pill("HOME", "btn") + ' <span class="te-or">OR</span> ' + pill("F#5", "bkey"),
            "ATOMIC KIT RELOAD (INSTANT / BAR-END)",
            "Snaps all 16 tracks back to your saved Kit snapshot cleanly without clicks.",
            "Press <strong>GLO + HOME</strong> for an instant drop-back, or tap the rightmost black key <strong>F#5</strong> to queue a perfectly quantized bar-end reload!",
            "green"
        )}
        {combo_card(
            pill("OP1", "bkey") + ' / ' + pill("OP2", "bkey"),
            "MUTE MATRIX, X.06 SOLO &amp; CTRL-ALL EXCLUDE",
            "<strong>OP1</strong> toggles 16-track Mute Mode; <strong>OP2 + 01–16</strong> excludes tracks (like Kick) from Control-All.",
            "In <strong>MUTE</strong> mode, tap <strong>01–16</strong> to mute/unmute, or press <strong>GLO + 01–16</strong> to <strong>SOLO</strong> a single track!",
            "yellow"
        )}
        {combo_card(
            pill("SAVE", "btn") + ' / ' + pill("GLO", "orange") + PLUS + pill("SAVE", "btn"),
            "SAVE KIT SNAPSHOT / SAVE FLASH BANK",
            "<strong>SAVE</strong> updates your RAM Reload Anchor; <strong>GLO + SAVE</strong> writes all 16 Kits, 16 Patterns, Song &amp; P-Locks to Flash.",
            "Build your custom kits in <code>K09–K16</code>, tap <strong>SAVE</strong> often, and press <strong>GLO + SAVE</strong> to store permanently with CRC32 brownout protection.",
            "blue"
        )}
        {combo_card(
            pill("GLO", "orange") + PLUS + pill("OCT - / +", "btn"),
            "SWITCH FLASH BANKS (A / B / C / D)",
            "Switches between 4 independent +Drive-style Flash Banks (64 Kits &amp; 64 Patterns total).",
            "Press <strong>GLO + OCT -</strong> or <strong>GLO + OCT +</strong> anytime (check <code>B:A..D</code> in the bottom-right corner).",
            "blue"
        )}
      </div>
    </section>

    <!-- CHAPTER 05: PATTERNS, CHAINS & SONG MODE -->
    <section class="chapter">
      <div class="ch-head"><span class="ch-num">05</span><h2>PATTERNS, CHAINS &amp; SONG MODE</h2></div>
      <p class="ch-lead">Arrange full tracks with 64-step patterns, polymetric track lengths, live pattern chaining, and a 64-row Song Mode (pre-loaded with Aphex Twin's 2-part <em>Flim</em> arrangement).</p>
      {svg_song}
      <div class="combo-grid">
        {combo_card(
            pill("SEQ", "btn") + ARROW + pill("01..16", "wkey"),
            "SELECT &amp; LIVE-CHAIN PATTERNS",
            "Switches between Patterns 01–16 when stopped, or queues a live multi-pattern chain while playing.",
            "Tap <strong>SEQ</strong> (<code>PAT</code> badge), then tap keys <strong>01, 01, 02, 03</strong> in order to chain them seamlessly!",
            "blue"
        )}
        {combo_card(
            pill("GLO", "orange") + PLUS + pill("SEQ", "btn"),
            "SONG MODE (64-ROW ARRANGER)",
            "Opens the Song Arranger (pre-loaded with <code>A01×2 → A02×2 → LOOP</code>).",
            "Tap <strong>01–16</strong> to add a pattern row, turn <strong>SELECT</strong> to pick a row, <strong>KNOB 1</strong> = Repeats, <strong>KNOB 2</strong> = Length, <strong>MONO</strong> = Clear Song, <strong>HOME</strong> = Exit.",
            "orange"
        )}
        {combo_card(
            pill("GLO", "orange") + PLUS + pill("SEL", "page") + ' / ' + pill("OP3..OP6", "bkey"),
            "PATTERN LENGTH (16–64) &amp; STEP PAGES",
            "<strong>GLO + SEL</strong> cycles 16 / 32 / 48 / 64 steps; <strong>OP3–OP6</strong> jump directly to Step Pages 1–4.",
            "For custom polymetric track lengths (1–64) &amp; scale dividers (<code>1× / 2× / 1/2× / 3/4×</code>), press <strong>GLO + EDIT</strong> (Global) and turn <strong>KNOB 1 / 2</strong>.",
            "yellow"
        )}
        {combo_card(
            pill("PITCH", "bkey") + ' / ' + pill("GLOBAL", "bkey") + ' / ' + pill("MONO", "bkey"),
            "COPY, PASTE &amp; CLEAR SHORTCUTS",
            "<strong>PITCH</strong> = Copy Track • <strong>GLOBAL</strong> = Paste Track • <strong>GLO + MONO</strong> = Clear Track.",
            "Hold <strong>GLO</strong> with <strong>PITCH / GLOBAL</strong> to Copy/Paste whole Patterns. Hold <strong>MONO + Step</strong> to clear P-Locks, or <strong>MONO + HOME</strong> to clear the entire Pattern!",
            "red"
        )}
      </div>
    </section>

    <!-- CHAPTER 06: UW+ LIVE SAMPLING -->
    <section class="chapter">
      <div class="ch-head"><span class="ch-num">06</span><h2>UW+ LIVE SAMPLING &amp; AUTO-REVERSE</h2></div>
      <p class="ch-lead">Resample your own live master bus (including Echo, Reverb, and Dynamix!) at <code>22.05 kHz</code> μ-law, then chop, re-pitch, and auto-reverse it in real time — just like the Elektron SPS-1 UW+ MKII.</p>
      {svg_uw}
      <div class="combo-grid">
        {combo_card(
            pill("15", "wkey") + ARROW + pill("ALGORITHM", "knob-purple") + ' (RAM-RC)',
            "STEP 1: CAPTURE THE LIVE MASTER BUS",
            "Records up to 0.56 s of live stereo-summed output into the UW RAM buffer.",
            "Select Track 15, dial <strong>RAM-RC</strong> with <strong>ALGORITHM</strong>, set <code>A:LEN</code> with <strong>KNOB 1</strong>, and tap key <strong>15</strong> (or place a step trig) while your groove plays!",
            "red"
        )}
        {combo_card(
            pill("16", "wkey") + ARROW + pill("ALGORITHM", "knob-purple") + ' (RAM-PL)',
            "STEP 2: SLICE &amp; AUTO-REVERSE PLAYBACK",
            "<code>A:PTCH</code> (0.2×–7×) • <code>B:DEC</code> • <code>C:STRT</code> (slice start) • <code>D:END</code> (slice end).",
            "Select Track 16, dial <strong>RAM-PL</strong>. Set <strong>KNOB 3 (STRT) &gt; KNOB 4 (END)</strong> for instant <strong>UW+ Auto-Reverse</strong>! P-Lock <code>STRT</code> &amp; <code>END</code> per step for jungle chops!",
            "green"
        )}
        {combo_card(
            pill("ALGORITHM", "knob-purple") + ' (E12-RM)',
            "E12 12-BIT ROM DRUM MACHINE (14 HITS)",
            "14 built-in classic 12-bit ROM drum hits (BD, SD, Toms, Clap, Hats, Cymbals, Shaker, Clave).",
            "Turn <strong>KNOB 1 (SMPL)</strong> to pick hits <code>0–63</code> forward — dial <strong>64–127</strong> for instant <strong>Reverse ROM hits</strong>!",
            "blue"
        )}
      </div>
    </section>

    <!-- CHAPTER 07: POCKET CHEAT SHEET & 8 FACTORY KITS -->
    <section class="chapter">
      <div class="ch-head"><span class="ch-num">07</span><h2>POCKET REFERENCE // 8 FACTORY KITS &amp; BLACK KEYS</h2></div>
      <div class="ref-two-col">
        <div class="ref-box">
          <h3>8 FACTORY KITS (K01–K08) + 8 USER (K09–K16)</h3>
          <table class="te-table">
            <tr><td><strong>K01 FLIM</strong></td><td>Aphex Twin IDM (F# Maj Rhodes/Bell, sub, breakbeat)</td></tr>
            <tr><td><strong>K02 MD-909</strong></td><td>Detroit / Berlin Techno (driven 909 + NFX-UC stab)</td></tr>
            <tr><td><strong>K03 MD-808</strong></td><td>Deep Electro / Miami Bass (long 808 + cowbell)</td></tr>
            <tr><td><strong>K04 DUB-X11</strong></td><td>Dub Techno (NFX-UC Min7/Min9 chords + dub Echo)</td></tr>
            <tr><td><strong>K05 IND-FM</strong></td><td>Industrial Warehouse FM (EFM-BD/SD/HH/XT clang)</td></tr>
            <tr><td><strong>K06 GLITCH</strong></td><td>Circuit-Bent (BCTR XOR bit-fold + gated RBOX)</td></tr>
            <tr><td><strong>K07 ACID</strong></td><td>Acid / Rave (screaming Q=24 filter + rave stabs)</td></tr>
            <tr><td><strong>K08 AMBIENT</strong></td><td>Plucked PI-KS strings, modal bells, 6s RBOX pads</td></tr>
            <tr><td><strong>K09–K16</strong></td><td>8 clean User Kits ready to build &amp; <code>GLO + SAVE</code></td></tr>
          </table>
        </div>
        <div class="ref-box">
          <h3>BLACK KEY MACRO RAIL (LEFT &rarr; RIGHT)</h3>
          <table class="te-table">
            <tr><td>{pill("OP1", "bkey")}</td><td>Toggle <strong>MUTE</strong> mode (<code>GLO + 01–16</code> = Solo!)</td></tr>
            <tr><td>{pill("OP2", "bkey")}</td><td>Hold + <code>01–16</code> = <strong>CTRL-ALL Exclude (EX)</strong></td></tr>
            <tr><td>{pill("OP3..OP6", "bkey")}</td><td>Jump to <strong>Step Pages 1–4</strong> (1–16 .. 49–64)</td></tr>
            <tr><td>{pill("PITCH", "bkey")}</td><td><strong>Copy Track</strong> (<code>+ GLO</code> = Copy Pattern)</td></tr>
            <tr><td>{pill("GLOBAL", "bkey")}</td><td><strong>Paste Track</strong> (<code>+ GLO</code> = Paste Pattern)</td></tr>
            <tr><td>{pill("MONO", "bkey")}</td><td><strong>Clear</strong> (<code>+Step</code>=PLK • <code>+GLO</code>=Trk • <code>+HOME</code>=Pat)</td></tr>
            <tr><td>{pill("POLY", "bkey")}</td><td>Quick Tap-Audition / Cue</td></tr>
            <tr><td>{pill("F#5", "bkey")}</td><td><strong>Bar-End Kit Reload</strong> (<code>+ GLO</code> = Instant)</td></tr>
          </table>
        </div>
      </div>
      <div class="te-callout">
        <strong>USB-MIDI &amp; OTA TIP //</strong> Always connect via a <strong>USB-A &rarr; USB-C data cable</strong>. Incoming MIDI Notes <code>36–51</code> trigger Tracks 1–16 in PADS/STEP mode; all notes <code>0–127</code> play 6-voice chords in POLY mode; external 24-PPQN MIDI Clock syncs automatically.
      </div>
    </section>
    """

    css = """
    @page { size: letter; margin: 8mm 10mm; }
    * { box-sizing: border-box; }
    body {
      font-family: "Inter", "Helvetica Neue", Helvetica, Arial, sans-serif;
      background: #F4F3EF;
      color: #111111;
      margin: 0;
      padding: 18px;
      line-height: 1.42;
      font-size: 12.2px;
      -webkit-font-smoothing: antialiased;
    }
    .page-wrap { max-width: 920px; margin: 0 auto; }
    .cover-page {
      background: #F4F3EF;
      border: 2.5px solid #111;
      border-radius: 14px;
      padding: 20px 22px 18px;
      margin-bottom: 22px;
      page-break-after: always;
    }
    .te-topbar {
      display: flex; justify-content: space-between;
      font-family: "JetBrains Mono", ui-monospace, monospace;
      font-size: 9.5px; font-weight: 800; letter-spacing: 0.12em;
      border-bottom: 2px solid #111; padding-bottom: 8px; margin-bottom: 16px;
      color: #444;
    }
    .cover-tag {
      display: inline-block; background: #FF5500; color: #FFF;
      font-family: "JetBrains Mono", monospace; font-size: 10px; font-weight: 900;
      letter-spacing: 0.14em; padding: 3px 9px; border-radius: 3px;
    }
    .cover-hero h1 {
      font-size: 56px; font-weight: 900; letter-spacing: -0.04em;
      margin: 6px 0 6px; line-height: 0.95;
    }
    .cover-hero h1 span { color: #FF5500; }
    .cover-sub { font-size: 13.5px; color: #333; max-width: 720px; margin: 0 0 12px; }
    .te-swatches { display: flex; flex-wrap: wrap; gap: 7px; margin-bottom: 14px; }
    .sw {
      font-family: "JetBrains Mono", monospace; font-size: 9.5px; font-weight: 800;
      padding: 3px 9px; border-radius: 999px; border: 1.5px solid #111; letter-spacing: 0.05em;
    }
    .sw-blue   { background: #0077CC; color: #FFF; }
    .sw-orange { background: #FF5500; color: #FFF; }
    .sw-yellow { background: #FFB800; color: #111; }
    .sw-green  { background: #00A651; color: #FFF; }
    .sw-red    { background: #E52521; color: #FFF; }

    .chapter {
      background: #FFFFFF;
      border: 2px solid #111;
      border-radius: 12px;
      padding: 13px 16px 12px;
      margin-bottom: 14px;
      page-break-inside: avoid;
      page-break-after: always;
    }
    .chapter:last-child { page-break-after: auto; }
    .ch-head {
      display: flex; align-items: center; gap: 10px;
      border-bottom: 2.5px solid #111; padding-bottom: 6px; margin-bottom: 6px;
    }
    .ch-num {
      background: #111; color: #FFB800;
      font-family: "JetBrains Mono", monospace; font-size: 15px; font-weight: 900;
      padding: 2px 8px; border-radius: 4px;
    }
    .ch-head h2 {
      margin: 0; font-size: 16px; font-weight: 900; letter-spacing: 0.04em; text-transform: uppercase;
    }
    .ch-lead { margin: 0 0 8px; color: #2B2B2B; font-size: 11.4px; }

    .hw-diagram { margin: 4px 0 9px; text-align: center; }
    .hw-diagram svg { width: 100%; max-height: 365px; height: auto; display: block; margin: 0 auto; border-radius: 10px; }
    .hw-diagram figcaption {
      font-family: "JetBrains Mono", monospace; font-size: 8.8px; font-weight: 800;
      letter-spacing: 0.08em; color: #555; margin-top: 4px; text-transform: uppercase;
    }

    .combo-grid {
      display: grid; grid-template-columns: 1fr 1fr; gap: 7px;
    }
    .combo-card {
      background: #F8F7F4; border: 1.8px solid #111; border-radius: 8px;
      padding: 7px 9px; border-left: 6px solid #FF5500;
      page-break-inside: avoid;
    }
    .combo-card.accent-blue   { border-left-color: #0077CC; }
    .combo-card.accent-green  { border-left-color: #00A651; }
    .combo-card.accent-red    { border-left-color: #E52521; }
    .combo-card.accent-yellow { border-left-color: #FFB800; }
    .combo-card.accent-purple { border-left-color: #7C3AED; }
    .combo-keys {
      display: flex; flex-wrap: wrap; align-items: center; gap: 4px;
      margin-bottom: 6px; padding-bottom: 5px; border-bottom: 1px dashed #CCC;
    }
    .combo-title {
      font-size: 11.5px; font-weight: 900; letter-spacing: 0.03em; margin-bottom: 3px;
      text-transform: uppercase; color: #111;
    }
    .combo-what, .combo-how { font-size: 10.7px; color: #222; margin-bottom: 2px; }
    .combo-what strong, .combo-how strong {
      font-family: "JetBrains Mono", monospace; font-size: 9.5px; color: #FF5500;
    }

    .te-key {
      display: inline-block; font-family: "JetBrains Mono", monospace;
      font-size: 10.5px; font-weight: 900; padding: 3px 8px; border-radius: 5px;
      border: 1.8px solid #111; box-shadow: 0 2.5px 0 #111; line-height: 1.1;
      background: #FFF; color: #111; white-space: nowrap;
    }
    .te-orange { background: #FF5500; color: #FFF; }
    .te-green  { background: #00A651; color: #FFF; }
    .te-red    { background: #E52521; color: #FFF; }
    .te-blue   { background: #0077CC; color: #FFF; }
    .te-purple { background: #7C3AED; color: #FFF; }
    .te-page   { background: #18181B; color: #FFB800; }
    .te-wkey   { background: #FFFFFF; color: #111; border-color: #111; }
    .te-bkey   { background: #1E1E22; color: #FFF; }
    .te-knob-blue   { border-radius: 999px; background: #0077CC; color: #FFF; padding: 3px 10px; }
    .te-knob-orange { border-radius: 999px; background: #FF5500; color: #FFF; padding: 3px 10px; }
    .te-knob-purple { border-radius: 999px; background: #7C3AED; color: #FFF; padding: 3px 10px; }
    .te-plus  { font-weight: 900; font-size: 13px; color: #FF5500; margin: 0 2px; }
    .te-arrow { font-weight: 900; font-size: 13px; color: #111; margin: 0 2px; }
    .te-or    { font-family: "JetBrains Mono", monospace; font-size: 9px; font-weight: 900; color: #777; margin: 0 2px; }

    .te-callout {
      background: #111; color: #F4F3EF; border-radius: 8px; padding: 9px 13px;
      font-size: 11px; margin-top: 10px; border-left: 6px solid #FFB800;
    }
    .te-callout strong { color: #FFB800; font-family: "JetBrains Mono", monospace; }
    code {
      font-family: "JetBrains Mono", monospace; font-size: 10.5px; font-weight: 700;
      background: #ECEAE4; color: #111; padding: 1px 4px; border-radius: 3px;
    }
    .te-callout code { background: #2A2A2E; color: #FFB800; }

    .ref-two-col { display: grid; grid-template-columns: 1.05fr 0.95fr; gap: 12px; }
    .ref-box { background: #F8F7F4; border: 1.8px solid #111; border-radius: 8px; padding: 10px; }
    .ref-box h3 {
      margin: 0 0 8px; font-family: "JetBrains Mono", monospace; font-size: 10.5px;
      font-weight: 900; letter-spacing: 0.08em; border-bottom: 2px solid #111; padding-bottom: 4px;
    }
    .te-table { width: 100%; border-collapse: collapse; font-size: 10.5px; }
    .te-table td { padding: 4px 5px; border-bottom: 1px solid #DDDAD0; vertical-align: middle; }
    .te-table tr:last-child td { border-bottom: none; }

    @media print {
      body { padding: 0; background: #FFF; }
      .cover-page, .chapter, .combo-card, .te-key, .te-callout, .sw, .ch-num {
        -webkit-print-color-adjust: exact; print-color-adjust: exact;
      }
    }
    """

    return f"""<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>MD-16 v3 — Field Guide (Teenage Engineering Edition)</title>
<style>{css}</style>
</head>
<body>
<div class="page-wrap">
{sections}
</div>
</body>
</html>"""


if __name__ == "__main__":
    out_html = pathlib.Path("md16/MD16_V3_TE_FIELD_GUIDE.html")
    content = build_html()
    out_html.write_text(content, encoding="utf-8")
    print(f"Generated {out_html} ({len(content)} bytes)")
