-- compact hardware upload
-- Hostage CTRL49 page: a branded startup screen followed by the live eight-knob page.
-- While mode is 0 the session plays the splash in through its loading dwell (set_intro, a frame
-- at a time), then calls set_mode(1) and redraws. The logo is uploaded as object 0x0210, a grey
-- coverage image the page tints orange.

local FRAME           = 64
local KNOB_PNG_ID     = 0x0200
local KNOB_DECODED_ID = 0x0201
local LOGO_PNG_ID     = 0x0210
local LOGO_DECODED_ID = 0x0211

local BLACK  = 0xFF07090D
local ORANGE = 0xFFFF9408
local WHITE  = 0xFFFFFFFF
local GREY   = 0xFFAAB2BF
local DIM    = 0xFF5A6B82
local DARK   = 0xFF596273
local ROW    = 0xFF161B24     -- a selected row, a key range's track
local READY  = 0xFF2DD4BF
local WARN   = 0xFFFF4D6A
-- A colour per part on LAYERS, by its place in the rack.
local PART_COLOURS = { 0xFFFF9408, 0xFF2DD4BF, 0xFF8B7CFF, 0xFFFF5C93,
                       0xFFFFB547, 0xFF5B9BFF, 0xFF7BD88F, 0xFFE6E9F5 }
local SUGGEST = 0xFF8B7CFF   -- DISCOVER: a sound you have never opened
local EMPTY  = 0xFF1A202A    -- a knob with nothing on it: its ring, barely there

-- The symbols under the logo in hostage_logo.png (make_symbols.py draws them there, and has the
-- same crops): grey coverage, so each is drawn in any colour. The keyboard's text is ASCII, so
-- the host marks states with characters ("> 3.2 122", "*clip", ">clip", "!label"); the page
-- draws these in their place.
local SYM = { play = { 0, 84, 11, 12 }, stop = { 14, 85, 10, 10 }, run = { 28, 85, 10, 10 },
              wait = { 42, 85, 10, 10 }, warn = { 56, 84, 13, 12 }, dot5 = { 72, 86, 5, 5 },
              dot7 = { 80, 85, 7, 7 }, ring11 = { 90, 84, 11, 11 }, ring17 = { 104, 82, 17, 17 } }

-- BEGIN LIVE SKIN PALETTES
local skins = {
    { 0xFF2E2E2C, 0xFFF0EEE6, 0xFFCDCAB9, 0xFFF0EEE6, 0xFF8A887E, 0xFF151816, 0xFF0C0E0D, 0xFF3A3A37, 0xFF8A887E, 0xFF6A6A64, 0xFF232624, 0xFFFFB73E, 0xFF9CFFD0, 0xFFFF7A5A, 0xFFE4E2DA, 0xFF0C0E0D, 0xFF2E2E2C, 2 },
    { 0xFFB4B9B3, 0xFF1C262B, 0xFF405053, 0xFFC8701E, 0xFF57605E, 0xFFDCC994, 0xFFEAD7A4, 0xFF9AA09A, 0xFF405053, 0xFF57605E, 0xFFC9B57E, 0xFF1D313E, 0xFF2F7A3A, 0xFF7B2B13, 0xFFFFFDF4, 0xFF1C262B, 0xFF1C262B, 3 },
    { 0xFF43281D, 0xFFF5DDB1, 0xFFCDB17F, 0xFFFFB060, 0xFFB29463, 0xFF24170F, 0xFF19100A, 0xFF5A3A28, 0xFFCDB17F, 0xFF99743B, 0xFF3A2617, 0xFFB29463, 0xFFFFD684, 0xFFE07A3A, 0xFFF5DDB1, 0xFF19100A, 0xFF43281D, 6 },
    { 0xFF0C172A, 0xFFDAFAFF, 0xFF7EB5CE, 0xFFFFD24D, 0xFF3D85AF, 0xFF0E2238, 0xFF050E1D, 0xFF153953, 0xFF7EB5CE, 0xFF3D85AF, 0xFF153953, 0xFF3D85AF, 0xFF4DE8FF, 0xFFFF5CD6, 0xFFCFEFFF, 0xFF050E1D, 0xFF0C172A, 6 },
    { 0xFF111111, 0xFFFFFFFF, 0xFF9A9A9A, 0xFFF09609, 0xFF7A7A7A, 0xFF262626, 0xFF1D1D1D, 0xFF2C2C2C, 0xFF6A6A6A, 0xFF6A6A6A, 0xFF3A3A3A, 0xFF1BA1E2, 0xFF8CBF26, 0xFFD80073, 0xFFE6E6E6, 0xFF111111, 0xFF111111, 0 },
    { 0xFF0F1424, 0xFFE6E9F5, 0xFF8890B0, 0xFFFFB547, 0xFF6B7393, 0xFF1F2742, 0xFF171D33, 0xFF232B48, 0xFF565E7E, 0xFF4A5378, 0xFF2B3456, 0xFF8B7CFF, 0xFF2DD4BF, 0xFFFF5C93, 0xFFD9DCE8, 0xFF1A1F33, 0xFF0F1424, 4 },
    { 0xFFEEEDE8, 0xFF151515, 0xFF6E6D68, 0xFF151515, 0xFF8C8B86, 0xFFE4E3DD, 0xFFF8F7F3, 0xFFCFCEC8, 0xFF8C8B86, 0xFF8C8B86, 0xFFCFCEC8, 0xFF2F5BEA, 0xFFFF6A13, 0xFF1A3DB8, 0xFFD2D1CB, 0xFF151515, 0xFF151515, 0 },
    { 0xFF1E4C8A, 0xFFE8F1FF, 0xFF9FC1EC, 0xFFFFD54A, 0xFF7FA5D6, 0xFF22508C, 0xFF183F74, 0xFF3568A9, 0xFF9FC1EC, 0xFF9FC1EC, 0xFF3568A9, 0xFF9FC1EC, 0xFFE8F1FF, 0xFFFF6B6B, 0xFFD6E6FA, 0xFF183F74, 0xFF1E4C8A, 2 },
    { 0xFFFFF1D0, 0xFF111111, 0xFF5A503F, 0xFFFFD23F, 0xFF7A6F5A, 0xFFEFE7D2, 0xFFFFFFFF, 0xFFE9DFC6, 0xFF5A503F, 0xFF111111, 0xFFD6CAA8, 0xFF3D7BFF, 0xFFE8317F, 0xFF111111, 0xFFEFE3C2, 0xFF111111, 0xFF111111, 4 },
    { 0xFFB5C57A, 0xFF1E2913, 0xFF56653A, 0xFF0B1205, 0xFF6E7E48, 0xFFA0B065, 0xFFA8B86D, 0xFF9AAA5E, 0xFF56653A, 0xFF1E2913, 0xFF93A358, 0xFF56653A, 0xFF0B1205, 0xFF1E2913, 0xFFC5D48A, 0xFF1E2913, 0xFFB5C57A, 0 },
    { 0xFFC31F26, 0xFFFFFFFF, 0xFFFFC9C4, 0xFFFFD447, 0xFFF09A94, 0xFF2A1012, 0xFF1A0D0E, 0xFF7A0D12, 0xFFFFC9C4, 0xFFFF6A60, 0xFF3A1416, 0xFFFF6A60, 0xFFFFE7E2, 0xFFFF6A5A, 0xFFF2E6E4, 0xFF2A0A0C, 0xFFC31F26, 3 },
    { 0xFF2D2D2F, 0xFFEDE6CF, 0xFFC9C4B5, 0xFFF2A33A, 0xFF8E8C86, 0xFF222224, 0xFF171718, 0xFF46464A, 0xFF8E8C86, 0xFF77746E, 0xFF333336, 0xFFF07F1A, 0xFFF2C514, 0xFFD7262A, 0xFFEDE6CF, 0xFF151516, 0xFF2D2D2F, 3 },
    { 0xFF151515, 0xFFF2F2F2, 0xFFBEBEBE, 0xFFF2F2F2, 0xFF9A9A9A, 0xFF141414, 0xFF060606, 0xFF2E2E2E, 0xFF9A9A9A, 0xFF6A6C6E, 0xFF222222, 0xFFC08A50, 0xFFFFB347, 0xFFFFC46B, 0xFFE8E4DA, 0xFF0A0A0A, 0xFF151515, 3 },
    { 0xFF58665C, 0xFFEDE4C8, 0xFFE3DCC6, 0xFFFFB04A, 0xFFA8AE9F, 0xFF0C1A10, 0xFF040D07, 0xFF3E4840, 0xFFD2CCB6, 0xFF87958A, 0xFF163A20, 0xFF4FD46E, 0xFF9DFFB0, 0xFFF2FFF4, 0xFFEDE4C8, 0xFF1E2620, 0xFF58665C, 2 },
}
-- END LIVE SKIN PALETTES
local skin, skin_decoded = 0, false
local neon_decoded = false
local IMAGE_WHITE = WHITE
local classic = { BLACK, WHITE, GREY, ORANGE, DIM, DARK, ROW }
local function role(index, fallback)
    local palette = skins[skin]
    if palette then return palette[index] end
    return fallback
end
local function panel(x,y,w,h,colour)
    local radius = math.min(3,role(18,0))
    if radius == 0 then draw_rect(x,y,w,h,colour)
    else
        draw_rect(x+radius,y,w-radius*2,h,colour)
        draw_rect(x,y+radius,w,h-radius*2,colour)
    end
    if skin == 9 then
        draw_rect(x,y,w,1,WHITE); draw_rect(x,y+h-1,w,1,WHITE)
        draw_rect(x,y,1,h,WHITE); draw_rect(x+w-1,y,1,h,WHITE)
    end
end
local function panel_colour(bg, ink)
    local colour = 0xFF000000
    for i = 0, 2 do
        local unit = 256 ^ i
        local a, b = math.floor(bg / unit) % 256, math.floor(ink / unit) % 256
        colour = colour + math.floor((a * 5 + b) / 6) * unit
    end
    return colour
end
function set_skin(args)
    local id = get_byte(args, 0)
    id = skins[id] and id or 0
    if skin == id then return end
    skin = id
    local palette = skins[skin] or classic
    BLACK, WHITE, GREY, ORANGE = palette[1], palette[2], palette[3], palette[4]
    DIM, DARK, ROW = palette[5] or GREY, palette[6] or GREY, palette[7] or panel_colour(BLACK, WHITE)
    READY, WARN = role(13,0xFF2DD4BF), role(4,0xFFFF4D6A)
    SUGGEST, EMPTY = role(12,0xFF8B7CFF), role(8,0xFF1A202A)
    if skin == 4 then
        if not neon_decoded then
            decode_image(14, 0x0240, 18, 0x0241, IMAGE_WHITE)
            neon_decoded = true
        end
    elseif skin ~= 0 and not skin_decoded then
        decode_image(14, 0x0220, 18, 0x0221, IMAGE_WHITE)
        skin_decoded = true
    end
end

local initialized = false
local mode = 0
local title = "HOSTAGE"
local active = 0
local labels = { "", "", "", "", "", "", "", "" }
local values = { 0, 0, 0, 0, 0, 0, 0, 0 }
-- A control page also sends each value as the plug-in writes it ("2.40 kHz") and which page of
-- how many it is (set_values past byte 12); nil when the host did not, and the page shows the
-- 0-127 positions as before.
local envelope_layout = false
local value_texts = nil
local page_number, page_count = 0, 0
-- The browser (set_values kind 7) sends no value texts, so its rings carry no numbers (the
-- full ring is the cursor; "127" and "0" said nothing), and the current sound for the strip.
local browse_line = ""

-- The performance page's extras, read from set_values bytes 9..11 (a control page sends nine
-- bytes, so they read 0 there and nothing extra is drawn): page kind, the beat in the bar
-- (1-based, 0 when stopped) and beats per bar. The pages that are not knob pages set their own
-- kind when the host sends them (set_check: 2, set_layers: 3, set_discover: 4, set_cue: 5,
-- set_changes: 6, set_meters: 8, set_live: 9);
-- set_values sets it back to a knob page: 0 a control page, 1 the performance page, 7 the browser.
local page_kind = 0
local beat = 0
local beats_per_bar = 4

-- Notes being held, by note number, with their velocity. Filled by the firmware's note hook
-- (hook 2), which calls note(args) with the raw MIDI bytes -- if this keyboard has it: the hook
-- is read from the Akai ADVANCE firmware, which runs the same runtime, and is not yet seen on a
-- CTRL49. Without it this stays empty and the strip is never drawn.
local held = {}
local held_count = 0

-- Which widget to mark dirty when a note arrives, so it shows without waiting for the host's
-- next redraw. The firmware tells a widget its id through set_widget_id; until it does, this
-- page's own target (2) is the best guess.
local WID = 2

local TITLE = text_data.new()
local VAL   = text_data.new()
local LBL   = text_data.new()
local SPLASH = text_data.new()
local WORDMARK = text_data.new()
local ROWTXT = text_data.new()     -- the stage pages: list rows, left
local ROWNUM = text_data.new()     -- and right
local SMALL  = text_data.new()     -- detail lines
local HEAD   = text_data.new()     -- a song or part name, larger
local CUEBIG = text_data.new()     -- CUE: the section playing
local CUENUM = text_data.new()     -- CUE: bars left, or the song's clock
local CUER   = text_data.new()     -- CUE: the tempo, right-aligned
local VALM   = text_data.new()     -- a knob's value when it is a longer text
local VALS   = text_data.new()     -- and when it is longer still
local STRIP  = text_data.new()     -- the bottom strip: the knob turned last, larger

local function configure_text()
    text_data.set(TITLE, {
        text = "", color = WHITE, font = 10, font_size = 18,
        just_ver = 1, just_hor = 1, bk_color = 0x00000000,
        border_width_top = 0, border_width_bottom = 0,
        border_width_left = 0, border_width_right = 0
    })
    text_data.set(VAL, {
        text = "", color = WHITE, font = 10, font_size = 20,
        just_ver = 1, just_hor = 1, bk_color = 0x00000000,
        border_width_top = 0, border_width_bottom = 0,
        border_width_left = 0, border_width_right = 0
    })
    text_data.set(LBL, {
        text = "", color = GREY, font = 9, font_size = 11,
        just_ver = 1, just_hor = 1, bk_color = 0x00000000,
        border_width_top = 0, border_width_bottom = 0,
        border_width_left = 0, border_width_right = 0
    })
    -- The wordmark in type, for when the logo image cannot be drawn (see draw_splash).
    text_data.set(WORDMARK, {
        text = "HOSTAGE", color = ORANGE, font = 10, font_size = 48,
        just_ver = 1, just_hor = 1, bk_color = 0x00000000,
        border_width_top = 0, border_width_bottom = 0,
        border_width_left = 0, border_width_right = 0
    })
    text_data.set(SPLASH, {
        text = "CTRL49 CONTROL SURFACE", color = GREY, font = 9, font_size = 13,
        just_ver = 1, just_hor = 1, bk_color = 0x00000000,
        border_width_top = 0, border_width_bottom = 0,
        border_width_left = 0, border_width_right = 0
    })
    local function plain(t, size, hor, font)
        text_data.set(t, {
            text = "", color = WHITE, font = font or 9, font_size = size,
            just_ver = 1, just_hor = hor, bk_color = 0x00000000,
            border_width_top = 0, border_width_bottom = 0,
            border_width_left = 0, border_width_right = 0
        })
    end
    plain(ROWTXT, 12, 0)
    plain(ROWNUM, 11, 2)
    plain(SMALL, 11, 0)
    plain(HEAD, 17, 0, 10)
    plain(CUEBIG, 30, 0, 10)
    plain(CUENUM, 40, 1, 10)
    plain(CUER, 17, 2, 10)
    plain(VALM, 14, 1, 10)
    plain(VALS, 11, 1, 10)
    plain(STRIP, 16, 0, 10)
end

-- The knob filmstrip decodes to 64 x 8192 pixels, about 2 MB, and the keyboard does nothing else
-- while it decodes. Decoding it in init put that work between upload and the splash's first
-- draw, and every splash draw then waited behind it, running just before set_mode(1) replaced
-- it: the keyboard showed black and then the knobs. So init decodes only the small logo, and the
-- strip is decoded when the knob page is first needed, which is while the splash is on screen.
local knobs_decoded = false
local function ensure_knobs()
    if knobs_decoded then return end
    decode_image(14, KNOB_PNG_ID, 18, KNOB_DECODED_ID, IMAGE_WHITE)
    knobs_decoded = true
end

function init(args)
    if initialized then return end
    configure_text()
    decode_image(14, LOGO_PNG_ID, 18, LOGO_DECODED_ID, IMAGE_WHITE)
    if pcall and set_hook_enabled then pcall(set_hook_enabled, 2, 1) end
    initialized = true
end

function set_widget_id(args)
    WID = get_byte(args, 0)
end

function note(args)
    local status = get_byte(args, 0)
    local number = get_byte(args, 1)
    local velocity = get_byte(args, 2)
    local kind = status - (status % 16)
    local on = kind == 144 and velocity > 0
    if on and held[number] == nil then held_count = held_count + 1 end
    if (not on) and held[number] ~= nil then held_count = held_count - 1 end
    if on then held[number] = velocity else held[number] = nil end
    if (page_kind == 1 or page_kind == 3 or page_kind == 9) and pcall and lua_widget_make_dirty then pcall(lua_widget_make_dirty, WID) end
end

function set_mode(args)
    mode = get_byte(args, 0)
    if mode ~= 0 then ensure_knobs() end
end

-- Reads a [length][ASCII] string at byte i (0-based); returns it and the byte after it.
local function read_string(args, i)
    local n = get_byte(args, i)
    return args:sub(i + 2, i + 1 + n), i + 1 + n
end

-- A laid-out control page: its widgets, each { kind, x, y, w, h, label, flags, position, text },
-- or nil for a page drawn the standard way. One table, since this chunk is near Lua's limit of
-- 200 locals.
local lay = nil

-- args is a Lua string (see VIP's set_text pattern): get_byte is 0-based, :sub is 1-based.
function set_labels(args)
    local i = 0
    local titleLen = get_byte(args, i); i = i + 1
    title = args:sub(i + 1, i + titleLen); i = i + titleLen
    for slot = 1, 8 do
        local n = get_byte(args, i); i = i + 1
        labels[slot] = args:sub(i + 1, i + n); i = i + n
    end
    -- A laid-out control page (Ctrl49ScreenLayout.h) adds what stays put: [76][1][count], then
    -- count x [kind][x/4][y/4][w/4][h/4][length][label]. Any other set_labels ends the layout.
    lay = nil
    if i + 2 < #args and get_byte(args, i) == 76 and get_byte(args, i + 1) == 1 then
        local count = get_byte(args, i + 2)
        i = i + 3
        lay = {}
        for k = 1, count do
            local w = { get_byte(args, i), get_byte(args, i + 1) * 4, get_byte(args, i + 2) * 4,
                        get_byte(args, i + 3) * 4, get_byte(args, i + 4) * 4 }
            w[6], i = read_string(args, i + 5)
            w[7], w[8], w[9] = 0, 0, ""
            lay[k] = w
        end
    end
end

function set_values(args)
    active = get_byte(args, 0)
    for slot = 1, 8 do
        values[slot] = get_byte(args, slot)
    end
    page_kind = get_byte(args, 9)
    if page_kind > 1 and page_kind ~= 7 then page_kind = 0 end
    beat = get_byte(args, 10)
    beats_per_bar = get_byte(args, 11)
    if beats_per_bar < 1 then beats_per_bar = 4 end
    if beats_per_bar > 16 then beats_per_bar = 16 end
    -- a control page's extension (Ctrl49RackDisplay.h): the page number, then each value's text
    value_texts = nil
    envelope_layout = false
    page_number, page_count = 0, 0
    browse_line = ""
    if #args > 13 then
        page_number = get_byte(args, 12)
        page_count = get_byte(args, 13)
        value_texts = {}
        local i = 14
        for slot = 1, 8 do value_texts[slot], i = read_string(args, i) end
        envelope_layout = page_kind == 0 and i < #args and get_byte(args, i) == 1
        -- a laid-out page's values: [2][count], then count x [flags][position][length][text],
        -- in the layout's order. Flags: 1 the control turned last, 2 assigned, 4 unresolved.
        if lay ~= nil and i + 1 < #args and get_byte(args, i) == 2 then
            local count = get_byte(args, i + 1)
            i = i + 2
            for k = 1, count do
                local flags, position = get_byte(args, i), get_byte(args, i + 1)
                local text
                text, i = read_string(args, i + 2)
                if lay[k] then lay[k][7], lay[k][8], lay[k][9] = flags, position, text end
            end
        end
        if page_kind == 7 then browse_line = read_string(args, i) end
    end
end

-- Beat dots at the right of the title: one per beat in the bar, the current one lit.
local function draw_beats()
    local size, gap = 6, 5
    local x = 470 - beats_per_bar * (size + gap)
    for b = 1, beats_per_bar do
        local colour = DARK
        if b == beat then
            if b == 1 then colour = ORANGE else colour = WHITE end
        end
        draw_rect(x + (b - 1) * (size + gap), 13, size, size, colour)
    end
end

-- The notes held on the keyboard, as a strip along the bottom: C2..C7, brighter for harder.
local LOW_NOTE, HIGH_NOTE = 36, 96
local function draw_held_notes()
    if held_count <= 0 then return end
    local span = HIGH_NOTE - LOW_NOTE + 1
    local width = 480 / span
    draw_rect(0, 266, 480, 1, DARK)
    for number, velocity in pairs(held) do
        if number >= LOW_NOTE and number <= HIGH_NOTE then
            local colour = DIM
            if velocity >= 96 then colour = ORANGE elseif velocity >= 48 then colour = WHITE end
            draw_rect(math.floor((number - LOW_NOTE) * width), 256, math.max(2, math.floor(width) - 1), 10, colour)
        end
    end
end

local function knob_pos(slot)
    local col = (slot - 1) % 4
    local row = 0
    if slot > 4 then row = 1 end
    return 31 + col * 118, 32 + row * 118
end

-- The logo is the one large image this page draws (440 px wide; the knob frames are 64). If the
-- device will not draw it, the error must not take the rest of the splash with it: on the first
-- hardware run the keyboard showed a black screen here while the app's preview showed the logo.
-- So the text goes first, the logo is attempted under pcall, and the wordmark in type stands in
-- when it fails.
--
-- COLOUR. The device tints an image only if it decodes to an 8-bit buffer, and it does that only
-- for an 8-bit grey palette PNG, the grey level being coverage: every image VIP tints is one (its
-- arc filmstrips, arrows, tabs), and VIP says so beside its decode_image ("Passing white to create
-- an 8-bit buffer"). An RGBA PNG decodes to colour and the tint is ignored, which is why the logo
-- and every knob came out white. Both images are grey palette PNGs now; see make_filmstrip.py.
--
-- THE INTRO. The splash plays in while the keyboard loads: the emblem fades in, then the solid ST
-- in the middle of the wordmark, then HO and AGE either side of it, then the caption and the bar.
-- The keyboard keeps no time, so the host sends the frame number (set_intro, 20 a second, from
-- Ctrl49Session's loading dwell) and each frame is drawn from that number alone: a late redraw
-- shows the right picture rather than slowing the intro down.
--
-- A fade is the tint walking from the background to the colour. A coverage image drawn in a
-- colour part of the way there is that image at that opacity, and tinting is the one thing about
-- these images already seen working on the CTRL49. (A translucent colour, Akai's own way to fade,
-- has not been tried on this keyboard.)
local INTRO_EMBLEM  = { 2, 14 }      -- frames: from, to
local INTRO_ST      = { 14, 22 }
local INTRO_SIDES   = { 22, 30 }
local INTRO_CAPTION = { 30, 36 }
local INTRO_END     = 36
local intro = INTRO_END             -- a host that does not play the intro gets the whole splash

-- The logo's parts, as crops of hostage_logo.png (x, y, w, h in the image, which is drawn at
-- 20, 84). T's crossbar overhangs A's left leg in columns 304-312, so the two are split there by
-- rows: the bar above row 29, the foot of the leg from row 29 down. ctrl49KnobPage.test.js holds
-- the crops to the image: every lit pixel in exactly one part, and no letter cut in two.
local LOGO_EMBLEM = { { 0, 0, 124, 80 } }
local LOGO_ST     = { { 232, 0, 72, 80 }, { 304, 0, 9, 29 } }
local LOGO_SIDES  = { { 135, 0, 94, 80 }, { 313, 0, 127, 80 }, { 304, 29, 9, 51 } }

-- set_intro [frame high][frame low]
function set_intro(args)
    intro = get_byte(args, 0) * 256 + get_byte(args, 1)
end

-- How far a step of the intro has got, 0 to 1, eased so it starts and lands softly.
local function intro_step(span)
    local t = (intro - span[1]) / (span[2] - span[1])
    if t <= 0 then return 0 end
    if t >= 1 then return 1 end
    return t * t * (3 - 2 * t)
end

-- `colour` `t` of the way from the background: 0 is the background, 1 the colour itself.
local function faded(colour, t)
    if t >= 1 then return colour end
    local out = 0xFF000000
    for _, unit in ipairs({ 65536, 256, 1 }) do
        local from = math.floor(BLACK / unit) % 256
        local to = math.floor(colour / unit) % 256
        out = out + math.floor(from + (to - from) * t + 0.5) * unit
    end
    return out
end

-- One part of the logo at `t` of its fade. False when the device would not draw it.
local function draw_logo_part(crops, t)
    if t <= 0 then return true end
    local colour = faded(ORANGE, t)
    for _, c in ipairs(crops) do
        if not pcall(draw_image, 18, LOGO_DECODED_ID, 20 + c[1], 84 + c[2], c[1], c[2], c[3], c[4], colour) then
            return false
        end
    end
    return true
end

local function draw_splash()
    local caption = intro_step(INTRO_CAPTION)
    if caption > 0 then
        text_data.set(SPLASH, { color = faded(GREY, caption) })
        draw_text(SPLASH, 0, 180, 480, 24)
    end
    local drawn = false
    if pcall then
        drawn = draw_logo_part(LOGO_EMBLEM, intro_step(INTRO_EMBLEM))
            and draw_logo_part(LOGO_ST, intro_step(INTRO_ST))
            and draw_logo_part(LOGO_SIDES, intro_step(INTRO_SIDES))
    end
    if not drawn then
        local letters = intro_step({ INTRO_ST[1], INTRO_SIDES[2] })
        if letters > 0 then
            text_data.set(WORDMARK, { color = faded(ORANGE, letters) })
            draw_text(WORDMARK, 0, 84, 480, 80)
        end
    end
    if caption > 0 then
        draw_rect(192, 222, 96, 2, faded(DIM, caption))
        draw_rect(192, 222, 48, 2, faded(ORANGE, caption))
    end
end

-- --- the stage pages ------------------------------------------------------------------------------

local function say(t, text, colour, x, y, w, h)
    text_data.set(t, { text = text, color = colour })
    draw_text(t, x, y, w, h)
end

local function outline(x, y, w, h, colour)
    draw_rect(x, y, w, 1, colour)
    draw_rect(x, y + h - 1, w, 1, colour)
    draw_rect(x, y, 1, h, colour)
    draw_rect(x + w - 1, y, 1, h, colour)
end

-- A symbol from under the logo (SYM), in a colour.
local function symbol(name, x, y, colour)
    local s = SYM[name]
    draw_image(18, LOGO_DECODED_ID, x, y, s[1], s[2], s[3], s[4], colour)
end

local function title_bar(text, right)
    if skin ~= 0 then
        if skin == 13 then
            for side=0,1 do
                for strip=0,1 do draw_image(18,0x0221,side*476,25+strip*116,645,616,4,116,IMAGE_WHITE) end
            end
        end
        if skin == 4 then
            draw_image(18, 0x0241, 0, 0, 0, 0, 480, 24, IMAGE_WHITE)
            draw_image(18, 0x0241, 0, 250, 0, 252, 480, 20, IMAGE_WHITE)
        else
            draw_rect(0, 3, 480, 21, ROW)
        end
        say(HEAD, text, WHITE, 10, 0, 134, 24)
        say(ROWNUM, right, GREY, 146, 1, 324, 22)
        return
    end
    text_data.set(TITLE, { text = text, color = WHITE })
    draw_text(TITLE, 0, 5, 480, 22)
    if right ~= "" then say(ROWNUM, right, GREY, 240, 6, 232, 20) end
end

-- SOUNDCHECK: set_check (Ctrl49StagePages.h has the bytes). The setlist on the left, each song
-- ready, with problems, or not checked yet, and its measured level; the selected song on the
-- right: what it was checked against, its problems as the check words them, its level.
local check = { count = 0, first = 0, rows = 0, selected = 0, current = 0, ready = 0, problems = 0,
                unchecked = 0, list = {}, basis = "", total = 0, lines = {}, peak = 0, rms = 0, seconds = 0 }

function set_check(args)
    local i = 0
    check.count = get_byte(args, 0); check.first = get_byte(args, 1); check.rows = get_byte(args, 2)
    check.selected = get_byte(args, 3); check.current = get_byte(args, 4)
    check.ready = get_byte(args, 5); check.problems = get_byte(args, 6); check.unchecked = get_byte(args, 7)
    i = 8
    check.list = {}
    for r = 1, check.rows do
        local row = { status = get_byte(args, i), level = get_byte(args, i + 1), problems = get_byte(args, i + 2),
                      load = get_byte(args, i + 3) }
        row.name, i = read_string(args, i + 4)
        check.list[r] = row
    end
    check.basis, i = read_string(args, i)
    check.total = get_byte(args, i); local n = get_byte(args, i + 1); i = i + 2
    check.lines = {}
    for l = 1, n do check.lines[l], i = read_string(args, i) end
    check.peak = get_byte(args, i); check.rms = get_byte(args, i + 1); check.seconds = get_byte(args, i + 2)
    check.flags = get_byte(args, i + 3)
    page_kind = 2
end

-- A load byte as words: tenths of a second, 0 never recalled, 255 gave up waiting.
local SLOW_LOAD = 51           -- 5.0 s: slow enough that preloading it matters
local function load_text(b)
    if b == 255 then return "GAVE UP" end
    return string.format("%.1fs", (b - 1) / 10)
end

local function level_text(b)
    if b == 0 then return "-" end
    return tostring(b - 61) .. " dB"
end

local function draw_check()
    local head = "NOTHING CHECKED YET"
    if check.count == 0 then head = "NO SETLIST"
    elseif check.problems > 0 then head = tostring(check.problems) .. " OF " .. tostring(check.count) .. " WITH PROBLEMS"
    elseif check.unchecked == 0 then head = "ALL " .. tostring(check.count) .. " READY" end
    title_bar("SOUNDCHECK", head)
    -- the summary
    local words = { { check.ready, " READY", READY }, { check.problems, " WITH PROBLEMS", WARN },
                    { check.unchecked, " NOT CHECKED", DIM } }
    for k = 1, 3 do
        local x = 12 + (k - 1) * 156
        draw_rect(x, 37, 8, 8, words[k][3])
        local c = GREY
        if words[k][1] > 0 then c = WHITE end
        say(ROWTXT, tostring(words[k][1]) .. words[k][2], c, x + 14, 32, 140, 18)
    end
    draw_rect(0, 53, 480, 1, ROW)
    -- the setlist
    for r = 1, check.rows do
        local row = check.list[r]
        local index = check.first + r - 1
        local y = 58 + (r - 1) * 19
        if index == check.selected then draw_rect(6, y, 236, 18, ROW) end
        local mark = DIM
        if row.status == 1 then mark = READY elseif row.status == 2 then mark = WARN end
        draw_rect(12, y + 5, 8, 8, mark)
        local c = WHITE
        if row.status == 0 then c = GREY end
        if index + 1 == check.current then c = ORANGE end
        say(ROWTXT, row.name, c, 28, y, 124, 18)
        if row.load > 0 then
            local lc = DIM
            if row.load >= SLOW_LOAD then lc = WARN end
            say(ROWNUM, load_text(row.load), lc, 150, y, 32, 18)
        end
        -- the measured level, so a song much louder than the rest stands out
        if row.level > 0 then
            draw_rect(186, y + 8, 48, 2, DARK)
            draw_rect(186, y + 7, math.floor(row.level * 48 / 61), 4, GREY)
        end
    end
    draw_rect(247, 58, 1, 190, ROW)
    -- the selected song
    local sel = check.list[check.selected - check.first + 1]
    if sel ~= nil then
        say(HEAD, sel.name, WHITE, 256, 56, 218, 24)
        local status = "NOT CHECKED YET"
        if sel.status == 1 then status = "READY" elseif sel.status == 2 then
            status = tostring(check.total) .. " PROBLEM"
            if check.total ~= 1 then status = status .. "S" end
        end
        local sc = DIM
        if sel.status == 1 then sc = READY elseif sel.status == 2 then sc = WARN end
        say(ROWTXT, status, sc, 256, 82, 218, 18)
        if check.basis ~= "" then say(SMALL, "CHECKED AGAINST " .. check.basis, GREY, 256, 100, 218, 16) end
        for l = 1, #check.lines do say(SMALL, check.lines[l], WHITE, 256, 120 + (l - 1) * 18, 218, 16) end
        if check.total > #check.lines then
            say(SMALL, "AND " .. tostring(check.total - #check.lines) .. " MORE IN THE APP", GREY, 256, 120 + #check.lines * 18, 218, 16)
        end
        local level = "LEVEL NOT MEASURED"
        if check.rms > 0 then
            level = "LEVEL " .. level_text(check.rms) .. "   PEAK " .. level_text(check.peak) .. "   " .. tostring(check.seconds) .. " S"
        end
        say(SMALL, level, GREY, 256, 214, 218, 16)
        -- how long it took to load when last recalled, and what to do when that is slow
        local load, lc = "NOT RECALLED YET", GREY
        if sel.load == 255 then load, lc = "GAVE UP WAITING FOR IT TO LOAD", WARN
        elseif sel.load > 0 then
            load = "LOADED IN " .. load_text(sel.load)
            if check.flags % 2 == 1 then load = load .. ", PRELOADED"
            elseif sel.load >= SLOW_LOAD then
                lc = WARN
                if math.floor(check.flags / 2) % 2 == 1 then load = load .. ": TURN PRELOAD ON" end
            end
        end
        say(SMALL, load, lc, 256, 232, 218, 16)
    end
    say(SMALL, "E1 SONG   E8 CHECKS AGAIN", DARK, 12, 250, 300, 16)
end

-- LAYERS: set_layers (Ctrl49StagePages.h). Every part's key range as a band over the 49 keys,
-- its velocity range and transpose, and as notes are played a light under every part that
-- answers each one. The notes come from the host, and from this page's own note hook where the
-- keyboard has one.
local layers = { count = 0, first = 0, rows = 0, focused = 0, key = 36, parts = {}, held = {} }

function set_layers(args)
    layers.count = get_byte(args, 0); layers.first = get_byte(args, 1); layers.rows = get_byte(args, 2)
    layers.focused = get_byte(args, 3); layers.key = get_byte(args, 4)
    local i = 5
    layers.parts = {}
    for r = 1, layers.rows do
        local p = { lo = get_byte(args, i), hi = get_byte(args, i + 1), vlo = get_byte(args, i + 2),
                    vhi = get_byte(args, i + 3), tr = get_byte(args, i + 4) - 64, flags = get_byte(args, i + 5),
                    group = get_byte(args, i + 6), source = get_byte(args, i + 7) % 16,
                    alloc = math.floor(get_byte(args, i + 7) / 16), llo = get_byte(args, i + 8),
                    lhi = get_byte(args, i + 9), fade = get_byte(args, i + 10) }
        p.name, i = read_string(args, i + 11)
        layers.parts[r] = p
    end
    layers.held = {}
    local n = get_byte(args, i); i = i + 1
    for k = 1, n do
        layers.held[get_byte(args, i)] = get_byte(args, i + 1)
        i = i + 2
    end
    layers.last = nil
    if i + 1 + layers.rows < #args then
        layers.last = get_byte(args, i)
        layers.velocity = get_byte(args, i + 1)
        for r = 1, layers.rows do layers.parts[r].percent = get_byte(args, i + 1 + r) end
    end
    page_kind = 3
end

local WHITE_OF = { 0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6 }
local NAMES = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" }
local function is_black(pc) return pc == 1 or pc == 3 or pc == 6 or pc == 8 or pc == 10 end
local function note_name(n) return NAMES[n % 12 + 1] .. tostring(math.floor(n / 12) - 1) end
local KX, KY, KW = 8, 196, 16           -- 29 white keys of 16 px, 48 tall

-- Where key n is drawn and how wide, on 49 keys from `first`; keys left or right of them are
-- pinned to the ends. key_x is LAYERS' keyboard, key_at any.
local function key_at(first, n)
    if n < first then return KX, 2 end
    if n > first + 48 then return KX + 29 * KW - 2, 2 end
    local w = math.floor((n - first) / 12) * 7 + WHITE_OF[(n - first) % 12 + 1]
    if is_black(n % 12) then return KX + (w + 1) * KW - 5, 10 end
    return KX + w * KW, KW - 1
end
local function key_x(n) return key_at(layers.key, n) end

-- A part the keys can reach: enabled, not muted, and taking its MIDI from the keyboard.
local function playable(p)
    return p.flags % 2 == 1 and math.floor(p.flags / 2) % 2 == 0 and math.floor(p.flags / 4) % 2 == 1
end

-- A part's weight in its layer group for a source value 0-127, as LayerRouter::memberWeight
-- reckons it: full inside its share, ramping over the crossfade either side of each end.
local function layer_weight(p, value)
    local x, low, high, fade = value / 127, p.llo / 127, math.max(p.llo, p.lhi) / 127, p.fade / 127
    if fade <= 0 then if x >= low and x <= high then return 1 end return 0 end
    local lower, upper = 1, 1
    if low > 0 then lower = math.max(0, math.min(1, (x - (low - fade)) / (2 * fade))) end
    if high < 1 then upper = math.max(0, math.min(1, ((high + fade) - x) / (2 * fade))) end
    return math.min(lower, upper)
end

local function answers(p, n, v)
    if not (playable(p) and n >= p.lo and n <= p.hi and v >= p.vlo and v <= p.vhi) then return false end
    if p.group > 0 and p.source == 0 then return layer_weight(p, v) > 0 end
    if p.group > 0 and p.source == 1 then return layer_weight(p, n) > 0 end
    return true
end

local LAYER_SOURCE = { "V", "K", "CC", "X", "M" }

local function draw_layers()
    -- what is sounding: the host's notes, and the note hook's where the keyboard has one
    local sounding = {}
    for n, v in pairs(layers.held) do sounding[n] = v end
    for n, v in pairs(held) do sounding[n] = v end
    local focus = layers.parts[layers.focused - layers.first + 1]
    local right = ""
    if focus ~= nil then
        right = focus.name .. "  " .. note_name(focus.lo) .. "-" .. note_name(focus.hi)
    end
    title_bar("LAYERS", right)
    -- one row a part: its range over the keys, lit where it answers a note being played
    for r = 1, layers.rows do
        local p = layers.parts[r]
        local y = 32 + (r - 1) * 20
        local colour = PART_COLOURS[(layers.first + r - 1) % 8 + 1]
        draw_rect(KX, y, 29 * KW - 1, 18, ROW)
        local x0 = key_x(p.lo)
        local x1, w1 = key_x(p.hi)
        if p.lo <= p.hi then
            local band = colour
            if not playable(p) then band = DARK end
            if p.group > 0 and p.source == 1 then
                -- a key layer: the band follows its weight, key by key, so a crossfade is a ramp
                for n = math.max(p.lo, layers.key), math.min(p.hi, layers.key + 48) do
                    local w = layer_weight(p, n)
                    if w > 0 and not is_black(n % 12) then
                        local kx, kw = key_x(n)
                        local h = 1 + math.floor(w * 4 + 0.5)
                        draw_rect(kx, y + 17 - h, kw, h, band)
                    end
                end
            else
                local top = y + 11 + math.floor((127 - p.vhi) * 6 / 126)
                local bottom = y + 11 + math.ceil((127 - p.vlo) * 6 / 126)
                draw_rect(x0, top, x1 + w1 - x0, math.max(1, bottom - top + 1), band)
            end
            -- a note it answers is a white notch in its band, below the name rather than over it
            for n, v in pairs(sounding) do
                if answers(p, n, v) and (n ~= layers.last or p.percent > 0) then
                    local kx, kw = key_x(n)
                    draw_rect(kx, y + 12, kw, 6, WHITE)
                end
            end
        end
        if layers.last ~= nil and layers.last >= layers.key and layers.last <= layers.key + 48 then
            local x, w = key_x(layers.last)
            local mark = DARK
            if p.percent > 0 then mark = WHITE end
            draw_rect(x, y + 12 + math.floor((127 - layers.velocity) * 4 / 126), w, 2, mark)
        end
        local text = p.name
        if p.vlo > 1 or p.vhi < 127 then text = text .. "  VEL " .. tostring(p.vlo) .. "-" .. tostring(p.vhi) end
        if p.tr ~= 0 then
            local t = tostring(p.tr)
            if p.tr > 0 then t = "+" .. t end
            text = text .. "  " .. t
        end
        if math.floor(p.flags / 2) % 2 == 1 then text = text .. "  MUTED" end
        if math.floor(p.flags / 4) % 2 == 0 then text = text .. "  FROM A PART" end
        local c = GREY
        if layers.first + r - 1 == layers.focused then
            c = WHITE
            outline(KX - 2, y - 1, 29 * KW + 3, 20, ORANGE)
        end
        local tx, room = x0 + 3, 196
        if p.group > 0 then
            -- its group at the right end: "L1 V" and, for anything but keys, a gauge of its
            -- share of the source (velocity, a controller, a macro) with the ramps drawn in
            local right = KX + 29 * KW - 4
            local tag = "L" .. tostring(p.group) .. " " .. (LAYER_SOURCE[p.source + 1] or "")
            if p.alloc == 1 then tag = tag .. " RR" elseif p.alloc == 2 then tag = tag .. " LB" end
            room = 146
            if p.source ~= 1 then
                for k = 0, 31 do
                    local h = math.floor(layer_weight(p, k * 127 / 31) * 9 + 0.5)
                    if h > 0 then draw_rect(right - 64 + k * 2, y + 11 - h, 2, h, colour) end
                end
                draw_rect(right - 64, y + 11, 64, 1, DARK)
                say(ROWNUM, tag, c, right - 120, y, 52, 14)
            else
                say(ROWNUM, tag, c, right - 56, y, 56, 14)
            end
        end
        if tx > KX + 29 * KW - 54 - room then tx = KX + 29 * KW - 54 - room end
        say(SMALL, text, c, tx, y, room, 14)
    end
    -- The range E2 / E3 are turning, again, where the eye is: the picked part's band right on top
    -- of the keys, and the white keys outside it greyed. The band in the part's row can be the
    -- whole screen away from the keys, too far to see at a glance which keys are in it, and the
    -- note names in the title have to be read (the owner at the keyboard, 2026-10-08).
    local in_lo, in_hi = 0, 127
    if focus ~= nil then
        in_lo, in_hi = focus.lo, focus.hi
        if in_lo <= in_hi then
            local x0 = key_x(in_lo)
            local x1, w1 = key_x(in_hi)
            local band = PART_COLOURS[layers.focused % 8 + 1]
            if not playable(focus) then band = DARK end
            draw_rect(x0, KY - 5, x1 + w1 - x0, 4, band)
        end
    end
    -- the keys, lit in the colour of the first part that answers each (grey when none does)
    for pass = 1, 2 do
        for k = 0, 48 do
            local n = layers.key + k
            local black = is_black(n % 12)
            if (pass == 1 and not black) or (pass == 2 and black) then
                local x, w = key_x(n)
                local v = sounding[n]
                local c = role(15,0xFFC9CEE0)
                if (n < in_lo or n > in_hi) then c = role(6,0xFF3D4250) end
                if black then c = role(16,0xFF161A2B) end
                if v ~= nil then
                    c = DIM
                    for r = layers.rows, 1, -1 do
                        if answers(layers.parts[r], n, v) then c = PART_COLOURS[(layers.first + r - 1) % 8 + 1] end
                    end
                end
                if black then draw_rect(x, KY, w, 30, c) else draw_rect(x, KY, w, 48, c) end
            end
        end
    end
    say(SMALL, "HOLD PAD 1 LOW  2 HIGH  3 SOFT  4 HARD    5 MUTE  8 BACK", GREY, 12, 242, 460, 14)
    say(SMALL, "E1 PART  2-3 KEYS  4 TRANS  5-6 VEL  7 FADE  8 GROUP", GREY, 12, 255, 460, 16)
end

-- CUE: set_cue (Ctrl49StagePages.h has the bytes). The setlist's cue screen: the song on stage
-- and its tempo, the section playing with the bars left in it (or the song's notes, when it has
-- no sections), its clock against the time planned, and what comes next. E1 picks another song
-- and pad 1 goes to it.
local cue = { songs = 0, current = 0, picked = 0, loading = 0, song_s = 0, set_s = 0, planned = 0, tempo = 0,
              bar = 0, bars = 0, ready = 255, song = "", section = "", next_section = "", next_song = "",
              picked_song = "", notes = {}, staying = 0, picked_section = "", chord = "", next_chord = "", tracks = {} }

function set_cue(args)
    local function two(i) return get_byte(args, i) + 256 * get_byte(args, i + 1) end
    cue.songs = get_byte(args, 0); cue.current = get_byte(args, 1); cue.picked = get_byte(args, 2)
    cue.loading = get_byte(args, 3); cue.song_s = two(4); cue.set_s = two(6); cue.planned = two(8)
    cue.tempo = two(10) / 10; cue.bar = get_byte(args, 12); cue.bars = get_byte(args, 13)
    cue.ready = get_byte(args, 14)
    local i = 15
    cue.song, i = read_string(args, i)
    cue.section, i = read_string(args, i)
    cue.next_section, i = read_string(args, i)
    cue.next_song, i = read_string(args, i)
    cue.picked_song, i = read_string(args, i)
    cue.notes = {}
    local n = get_byte(args, i); i = i + 1
    for k = 1, n do cue.notes[k], i = read_string(args, i) end
    cue.staying = get_byte(args, i); i = i + 1
    cue.picked_section, i = read_string(args, i)
    cue.chord, i = read_string(args, i)
    cue.next_chord, i = read_string(args, i)
    cue.tracks = {}
    n = get_byte(args, i); i = i + 1
    for k = 1, n do
        local t = { state = get_byte(args, i) }
        t.name, i = read_string(args, i + 1)
        cue.tracks[k] = t
    end
    page_kind = 5
end

local function clock(s)
    if s >= 3600 then return string.format("%d:%02d:%02d", math.floor(s / 3600), math.floor(s / 60) % 60, s % 60) end
    return string.format("%d:%02d", math.floor(s / 60), s % 60)
end

local function draw_cue()
    local accent = skin ~= 0 and ORANGE or PART_COLOURS[3]
    title_bar("CUE", cue.set_s > 0 and ("SET " .. clock(cue.set_s)) or "")
    if cue.current == 0 then
        say(HEAD, "NO SONG ON STAGE YET", WHITE, 12, 70, 456, 24)
        say(SMALL, "E1 picks a song, pad 1 goes to it; Shift + Page steps the set.", GREY, 12, 100, 456, 16)
        if cue.picked > 0 then say(ROWTXT, "GO TO: " .. cue.picked_song .. "   PAD 1 GOES", ORANGE, 12, 190, 456, 18) end
        return
    end
    say(SMALL, "SONG " .. tostring(cue.current) .. " OF " .. tostring(cue.songs), GREY, 12, 30, 200, 16)
    say(HEAD, cue.song, WHITE, 12, 46, 330, 26)
    if cue.tempo > 0 then say(CUER, string.format("%g BPM", cue.tempo), WHITE, 300, 46, 168, 26) end
    -- the section, or the notes when the song has none
    draw_rect(8, 80, 310, 88, ROW)
    draw_rect(324, 80, 148, 88, ROW)
    if cue.loading == 1 then
        say(HEAD, "LOADING THE SONG...", WARN, 18, 112, 290, 24)
    elseif cue.bars > 0 then
        say(CUEBIG, cue.section, accent, 18, 84, 290, 40)
        say(SMALL, "BAR " .. tostring(cue.bar) .. " OF " .. tostring(cue.bars), GREY, 18, 128, 130, 16)
        if cue.chord ~= "" then say(ROWNUM, tostring(cue.bars - cue.bar + 1) .. " LEFT", WHITE, 190, 128, 118, 16) end
        local w = math.floor(272 / math.min(cue.bars, 16))
        for b = 1, math.min(cue.bars, 16) do
            local c = DARK
            if b <= cue.bar then c = accent end
            draw_rect(18 + (b - 1) * w, 150, w - 4, 8, c)
        end
    elseif #cue.notes > 0 then
        for l = 1, #cue.notes do say(ROWTXT, cue.notes[l], WHITE, 18, 86 + (l - 1) * 24, 290, 20) end
    else
        say(SMALL, "NO SECTIONS OR NOTES FOR THIS SONG", DIM, 18, 116, 290, 16)
    end
    -- bars left, or the song's clock against the time planned for it
    if cue.bars > 0 and cue.loading == 0 and cue.chord ~= "" then
        say(SMALL, "CHORD", GREY, 334, 86, 128, 14)
        if #cue.chord > 5 then say(CUEBIG, cue.chord, WHITE, 334, 104, 134, 36)
        else say(CUENUM, cue.chord, WHITE, 324, 100, 148, 44) end
        if cue.next_chord ~= "" then say(ROWNUM, "THEN " .. cue.next_chord, GREY, 334, 148, 128, 16) end
    elseif cue.bars > 0 and cue.loading == 0 then
        say(SMALL, "BARS LEFT", GREY, 324, 86, 148, 14)
        say(CUENUM, tostring(cue.bars - cue.bar + 1), accent, 324, 104, 148, 50)
    else
        local over = cue.planned > 0 and cue.song_s > cue.planned
        local c = WHITE
        if over then c = WARN end
        say(SMALL, "SONG TIME", GREY, 324, 86, 148, 14)
        say(CUENUM, clock(cue.song_s), c, 324, 104, 148, 50)
        if cue.planned > 0 then say(SMALL, "OF " .. clock(cue.planned) .. " PLANNED", GREY, 330, 150, 140, 14) end
    end
    -- what comes next, or the song E1 has picked to go to
    draw_rect(8, 174, 464, 52, ROW)
    if cue.picked > 0 then
        say(SMALL, "GO TO", ORANGE, 18, 178, 200, 14)
        say(HEAD, cue.picked_song, WHITE, 18, 194, 300, 24)
        say(ROWNUM, "PAD 1 GOES", ORANGE, 330, 196, 132, 18)
    elseif cue.picked_section ~= "" then
        say(SMALL, cue.picked_section == cue.next_section and "NEXT" or "GO TO", ORANGE, 18, 178, 200, 14)
        say(HEAD, cue.picked_section, WHITE, 18, 194, 300, 24)
        say(ROWNUM, "PAD 2 GOES", ORANGE, 330, 196, 132, 18)
    elseif cue.staying == 1 then
        say(SMALL, "STAYING IN", ORANGE, 18, 178, 200, 14)
        say(HEAD, cue.section, WHITE, 18, 194, 300, 24)
        say(ROWNUM, "PAD 3 GOES ON", ORANGE, 330, 196, 132, 18)
    else
        say(SMALL, "NEXT", GREY, 18, 178, 200, 14)
        local upcoming = cue.next_section
        if upcoming == "" then upcoming = cue.next_song end
        if upcoming == "" then upcoming = "END OF THE SET" end
        say(HEAD, upcoming, WHITE, 18, 194, 220, 24)
        if cue.next_section ~= "" and cue.next_song ~= "" then say(ROWTXT, cue.next_song, GREY, 240, 196, 120, 20) end
        if cue.ready ~= 255 and cue.next_song ~= "" then
            local label = "READY"
            if cue.ready < 100 then label = "LOADING " .. tostring(cue.ready) .. "%" end
            say(SMALL, label, GREY, 370, 186, 96, 14)
            draw_rect(370, 206, 92, 3, DARK)
            draw_rect(370, 206, math.floor(cue.ready * 92 / 100), 3, READY)
        end
    end
    if cue.bars > 0 and #cue.notes > 0 then say(SMALL, cue.notes[1], GREY, 12, 230, 456, 16)
    elseif #cue.tracks > 0 then say(SMALL, "E1 SONG   E2 SECTION   PAD 3 STAYS   PADS 4-8 TRACKS", DARK, 12, 230, 456, 16) end
    -- the song's tracks over pads 4 to 8: played by the song, resting here, or left to you
    for k = 1, #cue.tracks do
        local t = cue.tracks[k]
        local x = 8 + (k - 1) * 93
        draw_rect(x, 248, 90, 20, ROW)
        local edge, ink = READY, WHITE
        if t.state == 0 then edge, ink = DIM, GREY end
        if t.state == 2 then edge, ink = ORANGE, ORANGE end
        draw_rect(x, 248, 3, 20, edge)
        local name = t.name
        if t.state == 2 then name = name .. ": YOU" end
        say(SMALL, name, ink, x + 8, 250, 82, 16)
    end
end

-- CHANGES: set_changes (Ctrl49StagePages.h has the bytes). The focused part's sound against a
-- save of it: each parameter that moved, from what to what, with a bar showing both. E1 listens
-- anywhere between the save and now, E2 picks a change, E3 puts it back, E4 walks back.
local chg = { state = 0, count = 0, first = 0, rows = 0, selected = 0, total = 0, listen = 100, back = 0,
              saves = 0, put_back = 0, sound = "", against = "", when = "", problem = "", list = {} }

function set_changes(args)
    chg.state = get_byte(args, 0); chg.count = get_byte(args, 1); chg.first = get_byte(args, 2)
    chg.rows = get_byte(args, 3); chg.selected = get_byte(args, 4)
    chg.total = get_byte(args, 5) + 256 * get_byte(args, 6); chg.listen = get_byte(args, 7)
    chg.back = get_byte(args, 8); chg.saves = get_byte(args, 9); chg.put_back = get_byte(args, 10)
    local i = 11
    chg.sound, i = read_string(args, i)
    chg.against, i = read_string(args, i)
    chg.when, i = read_string(args, i)
    chg.problem, i = read_string(args, i)
    chg.list = {}
    for r = 1, chg.rows do
        local row = { saved = get_byte(args, i), now = get_byte(args, i + 1) }
        row.name, i = read_string(args, i + 2)
        row.saved_text, i = read_string(args, i)
        row.now_text, i = read_string(args, i)
        chg.list[r] = row
    end
    page_kind = 6
end

local function draw_changes()
    local right = "NOTHING CHANGED"
    if chg.state == 0 then right = ""
    elseif chg.state == 2 then right = tostring(chg.count) .. " OF " .. tostring(chg.total) .. " CHANGED" end
    title_bar("CHANGES", right)
    local footer = "E1 LISTEN   E2 CHANGE   E3 PUT BACK   E4 WALK BACK"
    if chg.state == 0 then
        say(HEAD, "NOTHING TO COMPARE", WHITE, 12, 70, 456, 24)
        say(SMALL, chg.problem, GREY, 12, 100, 456, 16)
        say(SMALL, footer, DARK, 12, 250, 456, 16)
        return
    end
    say(HEAD, chg.sound, WHITE, 12, 30, 330, 24)
    local against = "AGAINST " .. chg.against
    if chg.when ~= "" then against = against .. ", " .. chg.when end
    say(SMALL, against, GREY, 12, 54, 330, 16)
    if chg.saves > 1 then say(ROWNUM, "SAVE " .. tostring(chg.back + 1) .. " OF " .. tostring(chg.saves), GREY, 340, 54, 128, 16) end
    -- where the part is playing between the save and now
    local accent = skin ~= 0 and ORANGE or PART_COLOURS[2]
    say(SMALL, "SAVED", GREY, 12, 74, 44, 14)
    say(ROWNUM, "NOW", GREY, 424, 74, 44, 14)
    draw_rect(60, 81, 360, 2, DARK)
    draw_rect(60, 81, math.floor(chg.listen * 360 / 100), 2, accent)
    draw_rect(60 + math.floor(chg.listen * 356 / 100), 76, 4, 12, WHITE)
    if chg.state == 1 then
        say(HEAD, "NOTHING CHANGED SINCE THIS SAVE", WHITE, 12, 120, 456, 24)
        if chg.saves > 1 then say(SMALL, "E4 walks back to older saves.", GREY, 12, 150, 456, 16) end
    end
    for r = 1, chg.rows do
        local row = chg.list[r]
        local index = chg.first + r - 1
        local y = 94 + (r - 1) * 19
        local c = GREY
        if index == chg.selected then
            draw_rect(6, y, 468, 18, ROW)
            c = WHITE
        end
        say(ROWTXT, row.name, c, 12, y, 158, 18)
        say(ROWNUM, row.saved_text, GREY, 170, y, 80, 18)
        say(ROWTXT, ">", DIM, 254, y, 10, 18)
        say(ROWTXT, row.now_text, c, 266, y, 80, 18)
        -- the saved value and the value now, on one bar
        draw_rect(352, y + 8, 116, 2, DARK)
        draw_rect(352 + math.floor(row.saved * 112 / 100), y + 4, 3, 10, GREY)
        draw_rect(352 + math.floor(row.now * 112 / 100), y + 4, 3, 10, accent)
    end
    if chg.put_back > 0 then
        say(ROWNUM, tostring(chg.put_back) .. " PUT BACK: E3 LEFT TAKES BACK", GREY, 200, 250, 268, 16)
        footer = "E1 LISTEN  E2 CHANGE  E3 PUT BACK"
    end
    say(SMALL, footer, DARK, 12, 250, 456, 16)
end

-- DISCOVER: set_discover (Ctrl49StagePages.h has the bytes). What you own and have never opened,
-- nearest first to what you keep loading. On the left the map, brightness across and attack up:
-- grey dots are the sounds you load most, YOU is their centre weighted by how often, and the
-- suggestions listed are lit. On the right the list, eight at a time, pad N auditioning row N.
local disc = { state = 0, count = 0, first = 0, rows = 0, selected = 0, never = 0, from = 0, kind = "",
               cx = 0, cy = 0, list = {}, like = "", like_loads = 0, points = {} }

function set_discover(args)
    disc.state = get_byte(args, 0); disc.count = get_byte(args, 1); disc.first = get_byte(args, 2)
    disc.rows = get_byte(args, 3); disc.selected = get_byte(args, 4)
    disc.never = get_byte(args, 5) + 256 * get_byte(args, 6); disc.from = get_byte(args, 7)
    local i = 8
    disc.kind, i = read_string(args, i)
    disc.cx = get_byte(args, i); disc.cy = get_byte(args, i + 1); i = i + 2
    disc.list = {}
    for r = 1, disc.rows do
        local row = { x = get_byte(args, i), y = get_byte(args, i + 1), percent = get_byte(args, i + 2),
                      kept = get_byte(args, i + 3) ~= 0 }
        row.name, i = read_string(args, i + 4)
        row.instrument, i = read_string(args, i)
        disc.list[r] = row
    end
    disc.like, i = read_string(args, i)
    disc.like_loads = get_byte(args, i); i = i + 1
    local n = get_byte(args, i); i = i + 1
    disc.points = {}
    for k = 1, n do disc.points[k] = { get_byte(args, i), get_byte(args, i + 1) }; i = i + 2 end
    page_kind = 4
end

local function thousands(n)
    local s = tostring(n)
    local out = ""
    while #s > 3 do out = "," .. s:sub(-3) .. out; s = s:sub(1, -4) end
    return s .. out
end

local MAP_X, MAP_Y, MAP_S = 12, 34, 168
local function map_xy(x, y) return MAP_X + math.floor(x * MAP_S / 100), MAP_Y + MAP_S - math.floor(y * MAP_S / 100) end

local function draw_discover()
    local right = thousands(disc.never) .. " NEVER OPENED"
    title_bar("DISCOVER", right)
    -- the map
    outline(MAP_X - 4, MAP_Y - 4, MAP_S + 9, MAP_S + 9, ROW)
    say(SMALL, "SLOW", DIM, MAP_X, MAP_Y - 2, 60, 14)
    say(SMALL, "BRIGHT", DIM, MAP_X + MAP_S - 60, MAP_Y + MAP_S - 14, 60, 14)
    for k = 1, #disc.points do
        local px, py = map_xy(disc.points[k][1], disc.points[k][2])
        symbol("dot5", px - 2, py - 2, DARK)
    end
    local sel = disc.list[disc.selected - disc.first + 1]
    if disc.state == 1 then
        for r = 1, disc.rows do
            local row = disc.list[r]
            local px, py = map_xy(row.x, row.y)
            symbol("dot7", px - 3, py - 3, SUGGEST)
        end
        if sel ~= nil then
            local px, py = map_xy(sel.x, sel.y)
            symbol("ring11", px - 5, py - 5, WHITE)
            symbol("dot5", px - 2, py - 2, WHITE)
        end
        -- YOU last, so no dot covers where your taste sits; its word clear of its ring, under it,
        -- or over it near the map's bottom edge
        local yx, yy = map_xy(disc.cx, disc.cy)
        symbol("ring17", yx - 8, yy - 8, ORANGE)
        local ly = yy + 11
        if ly + 14 > MAP_Y + MAP_S then ly = yy - 25 end
        draw_rect(yx - 14, ly + 1, 29, 12, BLACK)
        say(SMALL, "YOU", ORANGE, yx - 20, ly, 40, 14)
    end
    -- the list, or why there is none
    local footer = "E1 PICK  E2 REACH  E3 KIND  E4 KEEP  PADS AUDITION"
    if disc.state == 0 then
        say(HEAD, "NOT ENOUGH TO GO ON", WHITE, 196, 70, 276, 24)
        say(SMALL, "Load a few more sounds and this can tell", GREY, 196, 100, 276, 16)
        say(SMALL, "you what you'd like: " .. tostring(disc.from) .. " of 5 so far.", GREY, 196, 118, 276, 16)
        say(SMALL, footer, DARK, 12, 250, 460, 16)
        return
    end
    if disc.state == 2 or disc.rows == 0 then
        say(HEAD, "NOTHING NEW TO SUGGEST", WHITE, 196, 70, 276, 24)
        if disc.kind ~= "" then
            say(SMALL, "No " .. disc.kind .. " you have not opened: E3 for another kind.", GREY, 196, 100, 276, 16)
        else
            say(SMALL, "Every measured sound has been opened, or", GREY, 196, 100, 276, 16)
            say(SMALL, "nothing unopened is measured yet.", GREY, 196, 118, 276, 16)
        end
        say(SMALL, footer, DARK, 12, 250, 460, 16)
        return
    end
    for r = 1, disc.rows do
        local row = disc.list[r]
        local index = disc.first + r - 1
        local y = 32 + (r - 1) * 19
        if index == disc.selected then draw_rect(192, y, 282, 18, ROW) end
        say(ROWNUM, tostring(r), DIM, 192, y, 14, 18)
        if row.kept then draw_rect(211, y + 6, 6, 6, ORANGE) end
        local c = GREY
        if index == disc.selected then c = WHITE end
        say(ROWTXT, row.name, c, 222, y, 150, 18)
        say(ROWNUM, row.instrument, DIM, 330, y, 98, 18)
        draw_rect(434, y + 8, 34, 2, DARK)
        draw_rect(434, y + 7, math.floor(row.percent * 34 / 100), 4, SUGGEST)
    end
    draw_rect(192, 188, 282, 1, ROW)
    if sel ~= nil then
        local where = sel.name
        if sel.instrument ~= "" then where = where .. "  IN " .. sel.instrument end
        say(ROWTXT, where, WHITE, 192, 192, 282, 18)
        local like = tostring(sel.percent) .. "% LIKE WHAT YOU LOAD"
        if sel.kept then like = like .. ", KEPT" end
        say(SMALL, like, GREY, 192, 210, 282, 16)
        if disc.like ~= "" then
            local times = " TIMES"
            if disc.like_loads == 1 then times = " TIME" end
            say(SMALL, "NEAREST " .. disc.like .. ", LOADED " .. tostring(disc.like_loads) .. times, GREY, 192, 226, 282, 16)
        end
    end
    local kind = "ALL"
    if disc.kind ~= "" then kind = disc.kind end
    say(SMALL, "E1 PICK  E2 REACH  E3 " .. kind .. "  E4 KEEP  PADS AUDITION", DARK, 12, 250, 460, 16)
    say(ROWNUM, tostring(disc.selected + 1) .. " / " .. tostring(disc.count), DIM, 372, 250, 100, 16)
end

-- --- LIVE -------------------------------------------------------------------------------------------

-- set_live (Ctrl49StagePages.h has the bytes): the keys as they are played, every part's zone over
-- them, and the focused part's arpeggiator: its sixteen steps with the playhead, the notes it plays
-- marked on the keys. E1 picks a step, E2-E5 turn its velocity, octave, ratchets and chance, E6-E8
-- the gate, rate and mode; pad N turns step N of the cursor's half on or off, and Shift + pad N
-- ends the lane at that step. Sixteen places are always drawn: those past the end of a shorter
-- lane are faint, the cursor walks them too, and a line under eight of them says which the pads are.
local live = { flags = 0, mode = 0, spb = 4, gate = 50, steps = {}, cursor = 0, playing = 0, tempo = 0,
               key = 36, zones = {}, focused = 255, held = {}, arp = {}, part = "" }
local ARP_MODES = { "UP", "DOWN", "UP-DOWN", "DOWN-UP", "ORDER", "RANDOM", "CHORD", "PATTERN", "UP+DOWN", "CONVERGE", "DIVERGE", "PINKY", "THUMB" }
local RATE_NAMES = { [1] = "1/4", [2] = "1/8", [3] = "1/8T", [4] = "1/16", [6] = "1/16T", [8] = "1/32",
                     [12] = "1/32T", [16] = "1/64" }

function set_live(args)
    live.flags = get_byte(args, 0); live.mode = get_byte(args, 1); live.spb = get_byte(args, 2)
    live.gate = get_byte(args, 3)
    local count = get_byte(args, 4)
    live.cursor = get_byte(args, 5); live.playing = get_byte(args, 6)
    live.tempo = (get_byte(args, 7) + 256 * get_byte(args, 8)) / 10
    live.key = get_byte(args, 9)
    local zones = get_byte(args, 10)
    live.focused = get_byte(args, 11)
    local i = 12
    live.steps = {}
    for k = 1, count do
        live.steps[k] = { vel = get_byte(args, i), oct = (get_byte(args, i + 1) + 128) % 256 - 130, rat = get_byte(args, i + 2),
                          chance = get_byte(args, i + 3), tie = get_byte(args, i + 4) }
        i = i + 5
    end
    live.zones = {}
    for k = 1, zones do
        local z = { lo = get_byte(args, i), hi = get_byte(args, i + 1), playable = get_byte(args, i + 2) % 2 == 1 }
        z.name, i = read_string(args, i + 3)
        live.zones[k] = z
    end
    live.held = {}
    local n = get_byte(args, i); i = i + 1
    for k = 1, n do live.held[get_byte(args, i)] = true; i = i + 1 end
    live.arp = {}
    n = get_byte(args, i); i = i + 1
    for k = 1, n do live.arp[get_byte(args, i)] = true; i = i + 1 end
    live.part, i = read_string(args, i)
    live.melody = {}
    if i < #args then
        local length = get_byte(args, i)
        live.semitones = get_byte(args, i + 1) == 1
        for k = 1, length do live.melody[k] = get_byte(args, i + 1 + k) - 1 end
    end
    page_kind = 9
end

local function signed_int(v)
    if v > 0 then return "+" .. tostring(v) end
    return tostring(v)
end

local GX, GY, GP, GW, GH = 8, 30, 29, 27, 90   -- the step cells: x, y, pitch, width, height
local ZY, ZH = 124, 30                         -- the zones' band over the keys
local LY = 158                                 -- the keys
local PAST = 0xFF2E3644                        -- a place past the end of the lane: there, and not played

local function draw_live()
    local on = live.flags % 2 == 1
    local accent = PART_COLOURS[(live.focused == 255 and 0 or live.focused) % 8 + 1]
    local right = "ARP OFF"
    if on then right = "ARP " .. (ARP_MODES[live.mode + 1] or "?") .. " " .. (RATE_NAMES[live.spb] or ("1/" .. tostring(live.spb * 4))) end
    if live.part ~= "" then right = live.part .. "   " .. right end
    if live.tempo > 0 then right = right .. "   " .. tostring(math.floor(live.tempo + 0.5)) .. " BPM" end
    title_bar("LIVE", right)

    -- the steps: velocity as a bar, ratchets as dots, the octave and chance under them where they
    -- are not the plain ones
    local base, tall = GY + 62, 54
    for p = 1, 16 do
        local q = live.steps[p]
        local x = GX + (p - 1) * GP
        local playing = on and live.playing == p
        if skin >= 5 and q ~= nil then
            draw_image(18, 0x0221, x, GY, (skin - 1) * 50, 672, GW, GH, IMAGE_WHITE)
        elseif skin ~= 0 and q ~= nil then
            draw_rect(x, GY, GW, GH, ROW)
        end
        if p - 1 == live.cursor then draw_rect(x, GY, GW, GH, ROW) end
        local c = skin ~= 0 and ORANGE or DIM
        if playing then c = accent end
        if not on then c = DARK end
        if q == nil then
            -- past the end of the lane: a place, and nothing in it
            draw_rect(x + 11, base - 2, GW - 22, 2, role(8,PAST))
            q = { vel = 0, oct = 0, rat = 1, chance = 100, tie = 0 }
        elseif q.vel > 0 then
            local h = math.max(1, math.floor(q.vel * tall / 127))
            if h > 0 then draw_rect(x + 6, base - h, GW - 12, h, c) end
            local dots = q.rat * 5 - 2
            for j = 1, q.rat do draw_rect(x + math.floor((GW - dots) / 2) + (j - 1) * 5, GY + 3, 3, 3, c) end
            if q.tie == 1 then draw_rect(x + GW - 4, base - 2, 6, 2, c) end
        else
            draw_rect(x + 8, base - 2, GW - 16, 2, DARK)
        end
        if live.mode == 7 and live.melody and #live.melody > 0 then
            local pitch = live.melody[(p - 1) % #live.melody + 1]
            local label = pitch < 0 and "REST" or (live.semitones and signed_int(pitch - 12) or "D" .. tostring(pitch + 1))
            draw_rect(x + 1, base - 16, GW - 2, 14, ROW)
            say(SMALL, label, WHITE, x + 1, base - 16, GW - 2, 14)
        end
        if q.oct ~= 0 then say(SMALL, signed_int(q.oct), GREY, x, base + 3, GW, 12) end
        if q.chance < 100 then say(SMALL, tostring(q.chance) .. "%", DARK, x, base + 15, GW, 12) end
        if skin ~= 0 then
            if p - 1 == live.cursor then outline(x, GY, GW, GH, WHITE) end
            if playing then draw_rect(x + 2, GY + GH - 4, GW - 4, 3, ORANGE) end
        elseif playing then outline(x, GY, GW, GH, accent) end
    end
    -- where a lane shorter than sixteen ends and goes round: a bar in the gap after its last step
    if #live.steps > 0 and #live.steps < 16 then
        draw_rect(GX + #live.steps * GP - 2, GY, 2, GH, GREY)
    end
    -- the eight the pads are: the half the cursor is in
    local half = 0
    if live.cursor >= 8 then half = 8 end
    draw_rect(GX + half * GP, GY + GH + 1, 8 * GP - 2, 2, DIM)

    -- every part's zone over the keys, a band each, named where there is room
    local zones = #live.zones
    if zones > 0 then
        local zh = math.floor(ZH / zones)
        for k = 1, zones do
            local z = live.zones[k]
            local x0 = key_at(live.key, z.lo)
            local x1, w1 = key_at(live.key, z.hi)
            local y = ZY + (k - 1) * zh
            local c = PART_COLOURS[(k - 1) % 8 + 1]
            if not z.playable then c = DARK end
            if z.lo <= z.hi then draw_rect(x0, y, x1 + w1 - x0, zh - 1, c) end
            if zh >= 10 then
                local name = z.name
                if k - 1 == live.focused and on then name = name .. "  ARP" end
                say(SMALL, name, BLACK, x0 + 3, y - 1, 200, zh)
            end
        end
    end

    -- the keys: held in the colour of the first playable part whose zone has them, and the arp's
    -- notes marked with a dot near the front of the key
    for pass = 1, 2 do
        for k = 0, 48 do
            local n = live.key + k
            local black = is_black(n % 12)
            if (pass == 1 and not black) or (pass == 2 and black) then
                local x, w = key_at(live.key, n)
                local c = role(15,0xFFC9CEE0)
                if black then c = role(16,0xFF161A2B) end
                if live.held[n] or held[n] ~= nil then
                    c = DIM
                    for z = #live.zones, 1, -1 do
                        local zone = live.zones[z]
                        if zone.playable and n >= zone.lo and n <= zone.hi then c = PART_COLOURS[(z - 1) % 8 + 1] end
                    end
                end
                if live.arp[n] then c = accent end
                if black then draw_rect(x, LY, w, 30, c) else draw_rect(x, LY, w, 48, c) end
                if live.arp[n] then
                    local y = LY + 38
                    if black then y = LY + 21 end
                    draw_rect(x + math.floor((w - 5) / 2), y, 5, 5, BLACK)
                end
            end
        end
    end

    -- what the encoders turn, and where they are
    local q = live.steps[live.cursor + 1]
    local mode = "OFF"
    if on then mode = ARP_MODES[live.mode + 1] or "?" end
    local labels = { "STEP", "VEL", "OCTAVE", "RATCHET", "CHANCE", "GATE", "RATE", "MODE" }
    local values = { tostring(live.cursor + 1) .. " / " .. tostring(#live.steps), "-", "-", "-", "-",
                     tostring(live.gate) .. "%", RATE_NAMES[live.spb] or ("1/" .. tostring(live.spb * 4)), mode }
    if q ~= nil then      -- past the end of the lane there is no step for E2-E5 to turn
        values[2] = tostring(q.vel)
        if q.vel == 0 then values[2] = "REST" end
        values[3] = signed_int(q.oct)
        values[4] = "x" .. tostring(q.rat)
        values[5] = tostring(q.chance) .. "%"
    end
    for k = 1, 8 do
        local x = 4 + (k - 1) * 59
        if skin ~= 0 then draw_rect(x, 210, 57, 37, ROW) end
        say(SMALL, labels[k], DIM, x, 212, 57, 12)
        say(ROWTXT, values[k], k == 1 and WHITE or GREY, x, 226, 57, 18)
    end
    local steps = half == 8 and "9-16" or "1-8"
    say(SMALL, "BLUE B1-B8: STEPS " .. steps .. "     DRUM PADS: RACK ASSIGNMENTS", GREY, 8, 252, 464, 14)
end

-- --- METERS -----------------------------------------------------------------------------------------

-- The desk shares its eight channel positions with F1-F8. VOL is always the ninth strip.
local meters = { strips = 0, first = 0, bank = "", touched = 255, parts = {}, master = {0,0,0} }
local meter_hold, meter_clip = {}, {}
local HOLD_FRAMES, CLIP_FRAMES = 15, 30   -- at the 10 redraws a second HoSTage sends: 1.5 s, 3 s
local CLIP_BYTE = 115                     -- 0 dBFS (metersLevelByte)

local function meter_db(b) return (b - 1) / 2 - 57 end
local function meter_db_text(b)
    if b == 0 then return "-INF" end
    local tenths = math.floor(meter_db(b) * 10 + 0.5)
    local sign = ""
    if tenths > 0 then sign = "+" elseif tenths < 0 then sign = "-"; tenths = -tenths end
    return sign .. tostring(math.floor(tenths / 10)) .. "." .. tostring(tenths % 10)
end

local function meters_age(strip, l, r)
    local top = math.max(l, r)
    local hold = meter_hold[strip] or { 0, 0 }
    if top >= hold[1] then hold = { top, HOLD_FRAMES }
    elseif hold[2] > 0 then hold[2] = hold[2] - 1
    else hold = { top, 0 } end
    meter_hold[strip] = hold
    if top > CLIP_BYTE then meter_clip[strip] = CLIP_FRAMES
    elseif (meter_clip[strip] or 0) > 0 then meter_clip[strip] = meter_clip[strip] - 1 end
end

function set_meters(args)
    meters.strips = math.min(8,get_byte(args,2))
    meters.touched = get_byte(args,3)
    local i = 4
    local parts = {}
    for k = 1, meters.strips do
        local p = { l = get_byte(args,i), r = get_byte(args,i+1), fader = get_byte(args,i+2), flags = get_byte(args,i+3) }
        p.name,i = read_string(args,i+4)
        parts[k] = p
    end
    meters.master = {get_byte(args,i),get_byte(args,i+1),get_byte(args,i+2)}
    meters.bank,i = read_string(args,i+3)
    meters.first = get_byte(args,i)
    meters.total = get_byte(args,i+1)
    meters.mode = get_byte(args,i+2)
    i = i+3
    for k = 1, meters.strips do
        local p = parts[k]
        p.id,i = read_string(args,i)
        p.kind,p.pan,p.gr,p.state = get_byte(args,i),get_byte(args,i+1),get_byte(args,i+2),get_byte(args,i+3)
        i = i+4
        if not meters.parts[k] or meters.parts[k].id ~= p.id then meter_hold[k] = nil; meter_clip[k] = nil end
        meters_age(k,p.l,p.r)
    end
    local mix
    mix,i = read_string(args,i)
    if mix ~= meters.mix then
        meter_hold={}; meter_clip={}
        for k=1,meters.strips do meters_age(k,parts[k].l,parts[k].r) end
    end
    meters.mix = mix
    meters.mixSlot = get_byte(args,i)
    meters.mixNames = {}
    local count = get_byte(args,i+1)
    i=i+2
    for k=1,math.min(count,6) do meters.mixNames[k],i=read_string(args,i) end
    if #args >= i + meters.strips + 1 then
        for k=1,meters.strips do parts[k].handle = get_byte(args,i+k-1) end
        meters.master[4] = get_byte(args,i+meters.strips)
    end
    meters.parts = parts
    meters_age(9,meters.master[1],meters.master[2])
    page_kind = 8
end

local function desk_height(b)
    if b == 0 then return 0 end
    return math.max(0, math.min(134, math.floor((meter_db(b) + 48) * 134 / 54)))
end

local desk_modes = {
    {"M","Mute",0xFF50A9FF}, {"L","Listen",0xFF55DB87},
    {"S","Solo",0xFFFFD257}, {"O","On/Off",0xFFFF6565}
}

local function draw_desk_strip(k, name, l, r, fader, flags, gr, state, handle, kind)
    local x = 4 + (k - 1) * 52
    local accent = skin > 0 and skins[skin][2] or PART_COLOURS[(k-1)%8+1]
    outline(x,32,50,207,meters.touched == k-1 and WHITE or ROW)
    say(SMALL,name,WHITE,x+2,34,46,26)
    draw_rect(x+17,63,3,134,GREY)
    draw_rect(x+33,63,10,134,ROW)
    -- Older payloads carry only the gain readout. Convert dB back to linear travel.
    if handle == nil then handle = fader == 0 and 0 or math.floor(67 * 10^(meter_db(fader)/20) + 0.5) end
    local y = 196-math.min(134,handle)
    if skin > 0 then
        local id,sx,sy = 0x0221,(skin-1)*50,616
        if skin == 4 then id,sx,sy = 0x0241,112,592 end
        draw_image(18,id,x+1,y-17,sx,sy,34,40,IMAGE_WHITE)
    else
        draw_rect(x+4,y-2,25,5,accent)
    end
    for side = 0,1 do
        local h = desk_height(side == 0 and l or r)
        if h > 0 then
            if skin == 4 then draw_image(18,0x0241,x+34+side*5,197-h,148,592+144-h,3,h,IMAGE_WHITE)
            else draw_rect(x+33+side*6,197-h,4,h,accent) end
        end
    end
    local held = desk_height(meter_hold[k][1])
    if held > 0 then draw_rect(x+33,197-held,10,1,WHITE) end
    if (meter_clip[k] or 0) > 0 then draw_rect(x+32,60,12,3,WARN) end
    if gr > 0 then draw_rect(x+45,63,2,math.min(134,gr*4),WARN) end
    say(SMALL,meter_db_text(fader),WHITE,x+1,202,48,15)
    if k < 9 then
        draw_rect(x+2,220,46,16,0xFF101216)
        local active = { flags%2==1, state>=2, state%2==1, math.floor(flags/2)%2==0 }
        for i=1,(kind==0 and 4 or 3) do
            local item = desk_modes[i]
            say(SMALL,item[1],active[i] and item[3] or 0xFFAFB4BC,x+5+(i-1)*11,221,11,14)
        end
    end
end

local feedback_view = {}
function set_feedback(args)
    feedback_view.hz=get_byte(args,0)+256*get_byte(args,1)
    feedback_view.notch=get_byte(args,2)+256*get_byte(args,3)
    feedback_view.name=read_string(args,4)
    page_kind=18
end

local function draw_feedback()
    title_bar("FEEDBACK FINDER",feedback_view.name)
    local accent=skin>0 and skins[skin][2] or WHITE
    say(ROWTXT,feedback_view.hz>0 and tostring(feedback_view.hz).." Hz" or "Listening for a sustained ring",accent,12,65,450,36)
    say(ROWTXT,feedback_view.notch>0 and "Active notch: "..tostring(feedback_view.notch).." Hz" or "No notch applied",WHITE,12,130,450,36)
    say(SMALL,"PAD 1 APPLY    PAD 2 REMOVE    PAD 8 BACK",GREY,8,249,464,18)
end

local channel = {values={},positions={},hz={}}
function set_channel(args)
    channel.flags = get_byte(args,0)
    channel.selected = get_byte(args,1)
    local i = 2
    channel.name,i = read_string(args,i)
    channel.inserts,i = read_string(args,i)
    for k=1,8 do
        channel.positions[k] = get_byte(args,i)
        channel.values[k],i = read_string(args,i+1)
    end
    for k=1,4 do
        channel.hz[k] = get_byte(args,i)+256*get_byte(args,i+1)
        i=i+2
    end
    page_kind=17
end

local function draw_channel()
    local labels={"Trim","Gate","Low shelf","Low mid","High mid","High shelf","Threshold","Ratio"}
    local pads={"HP","Gate","EQ","Comp","Listen"}
    local accent = skin > 0 and skins[skin][2] or WHITE
    title_bar("CHANNEL",channel.name)
    for k=1,8 do
        local x=6+((k-1)%4)*118
        local y=31+math.floor((k-1)/4)*74
        local selected=channel.selected==k-1
        outline(x,y,112,68,selected and accent or ROW)
        say(SMALL,labels[k],GREY,x+4,y+3,102,14)
        say(ROWTXT,channel.values[k],WHITE,x+4,y+18,102,24)
        if k>=3 and k<=6 then say(SMALL,tostring(channel.hz[k-2]).." Hz",accent,x+4,y+42,102,14) end
        draw_rect(x+4,y+61,102,2,ROW)
        if channel.positions[k]>0 then draw_rect(x+4,y+61,channel.positions[k],2,accent) end
    end
    for k=1,5 do
        local on=math.floor(channel.flags/2^(k-1))%2==1
        local x=6+(k-1)*92
        outline(x,184,86,23,on and accent or ROW)
        say(SMALL,pads[k],on and WHITE or GREY,x+4,188,78,15)
    end
    say(SMALL,channel.inserts=="" and "No plug-in inserts" or "Inserts: "..channel.inserts,GREY,8,218,464,22)
    say(SMALL,"SHIFT + E3-E6: BAND FREQUENCY      PAD 8: DESK",GREY,8,250,464,18)
end

local function draw_meters()
    local bank = meters.bank or ""
    if meters.total and meters.total > 8 then
        bank = bank .. "  " .. tostring(meters.first+1) .. "-" .. tostring(meters.first+meters.strips)
    end
    local mix = meters.mix and meters.mix~=""
    title_bar(mix and "MIX" or "DESK",bank)
    for k = 1,meters.strips do
        local p = meters.parts[k]
        draw_desk_strip(k,p.name,p.l,p.r,p.fader,p.flags,p.gr,p.state,p.handle,p.kind)
    end
    draw_desk_strip(9,mix and "MIX" or "MAIN",meters.master[1],meters.master[2],meters.master[3],0,0,0,meters.master[4])
    if mix then
        say(SMALL,"1-6 MIX   7 TALK   8 DESK   Shift + dial press: Feedback Finder",GREY,8,249,464,18)
        return
    end
    draw_rect(0,240,480,32,BLACK)
    draw_rect(5,244,470,23,ROW)
    outline(5,244,470,23,DIM)
    say(SMALL,"Button Mode:",GREY,12,248,70,16)
    local starts = {85,137,194,245}
    for i,item in ipairs(desk_modes) do
        local x = starts[i]
        draw_rect(x,252,7,7,item[3])
        say(SMALL,item[2],WHITE,x+10,248,44,16)
    end
    say(SMALL,"Shift + dial: Feedback Finder",GREY,308,248,160,16)
end

-- --- the knob pages -------------------------------------------------------------------------------

-- A label's state mark, taken off: "!" a control that is not connected (a control page) or a
-- sound that cannot load (the browser), "*" a
-- clip running and ">" one waiting (the performance page). Returns the name and its symbol.
local function unmark(label)
    local c = label:sub(1, 1)
    if (page_kind == 0 or page_kind == 7) and c == "!" then return label:sub(2), "warn" end
    if page_kind == 1 and c == "*" then return label:sub(2), "run" end
    if page_kind == 1 and c == ">" then return label:sub(2), "wait" end
    return label, nil
end

-- NEVER call lua_widget_make_dirty from draw(). The rings once eased towards a value that jumped,
-- which needs the keyboard to redraw when the page asks, and the page asked at the end of its
-- knob draws to find out whether it would. On the CTRL49 (2026-10-07) that froze the keyboard at
-- the first knob page: the HoSTage logo stayed up, and it answered nothing more, not even a
-- keepalive, until it was switched off and on. pcall does not catch it, and every command had
-- been acknowledged OK, so the app showed nothing wrong. With that one call gone the same page
-- ran. So every ring is drawn at its value, at once.

-- What a knob shows in its ring: the plug-in's text when the host sent it, else the position;
-- on the browser, nothing.
local function value_text(slot)
    if page_kind == 7 then return "" end
    local text = ""
    if value_texts ~= nil then text = value_texts[slot] end
    if text == "" then text = tostring(values[slot]) end
    return text
end

-- Horizontal distances show normalized parameter positions. The parameter readouts
-- keep the units supplied by the instrument; this is not a time-calibrated plot.
local function draw_envelope()
    title_bar(title, "ADSR")
    local roles = { "ATTACK", "DECAY", "SUSTAIN", "RELEASE" }
    local bound = true
    for i = 1, 4 do
        if labels[i] == "" or labels[i]:sub(1,1) == "!" then bound = false end
    end
    draw_rect(8, 30, 464, 120, ROW)
    if bound then
        local x, y = 16, 140
        local sustain = 140 - math.floor(values[3] * 100 / 127)
        local ends = { {18 + values[1], 40}, {8 + values[2], sustain}, {38, sustain}, {8 + values[4], 140} }
        for i = 1, 4 do
            local width, target = ends[i][1], ends[i][2]
            for dx = 0, width - 1, 3 do
                local w = math.min(3, width - dx)
                local a = y + math.floor((target - y) * dx / width)
                local b = y + math.floor((target - y) * (dx + w) / width)
                draw_rect(x + dx, math.min(a,b), w, math.abs(a-b) + 2, ORANGE)
            end
            x, y = x + width, target
            if skin == 4 then
                draw_image(18, 0x0241, x - 7, y - 7, 160, 592, 14, 14, IMAGE_WHITE)
            elseif skin ~= 0 then
                draw_image(18, 0x0221, x - 7, y - 7, (skin - 1) * 50, 658, 14, 14, IMAGE_WHITE)
            end
        end
    else
        say(ROWTXT, "Assign Attack, Decay, Sustain and Release in Surface", WHITE, 18, 76, 444, 24)
    end
    for i = 1, 8 do
        local x = 4 + (i - 1) % 4 * 118
        local y = i <= 4 and 158 or 204
        if i == active + 1 then outline(x, y, 116, 44, ORANGE) end
        local name = unmark(labels[i])
        say(SMALL, roles[i] or name, GREY, x + 3, y + 1, 110, 14)
        say(ROWTXT, name == "" and "-" or value_text(i), WHITE, x + 3, y + 17, 110, 22)
    end
    local name = unmark(labels[active + 1] or "")
    say(SMALL, name, GREY, 10, 252, 460, 16)
end

-- The 80px Screen Lab knobs retain their original size in both rows.
local function draw_neon_controls()
    local ink, dim, cyan = skins[4][2], skins[4][3], skins[4][4]
    draw_image(18, 0x0241, 0, 0, 0, 0, 480, 272, IMAGE_WHITE)
    say(HEAD, title, ink, 12, 0, 348, 22)
    say(ROWNUM, "PAGE " .. tostring(page_number) .. " / " .. tostring(page_count), dim, 360, 0, 108, 22)
    for slot = 1, 8 do
        local x = 8 + (slot - 1) % 4 * 118
        local y = slot <= 4 and 24 or 138
        local name, mark = unmark(labels[slot])
        local assigned = name ~= "" or values[slot] ~= 0 or (value_texts and value_texts[slot] ~= "")
        say(LBL, name, ink, x, y, 110, 16)
        local frame = values[slot] * 23 / 127 + 0.5
        frame = frame - frame % 1
        draw_image(18, 0x0241, x + 15, y + 16, (frame % 6) * 80, 272 + (frame - frame % 6) / 6 * 80, 80, 80, IMAGE_WHITE)
        say(VALM, assigned and value_text(slot) or "-", cyan, x + 8, y + 96, 94, 18)
        if mark == "warn" then symbol("warn", x + 93, y + 16, WARN) end
        if slot == active + 1 then
            for side = 0, 1 do
                local edge = y + 1 + side * 110
                draw_rect(x+1, edge, 12, 2, cyan)
                draw_rect(x+97, edge, 12, 2, cyan)
                draw_rect(x+1, edge-side*6, 2, 8, cyan)
                draw_rect(x+107, edge-side*6, 2, 8, cyan)
            end
            if assigned then say(LBL, name .. "   " .. value_text(slot), ink, 13, 252, 454, 20) end
        end
    end
end

local function draw_skinned_controls()
    if skin == 4 then draw_neon_controls(); return end
    local palette = skins[skin]
    local bg, ink, label, accent = palette[1], palette[2], palette[3], palette[4]
    draw_rect(0, 0, 480, 272, bg)
    draw_rect(0, 0, 480, 3, accent)
    say(TITLE, title, ink, 0, 5, 480, 22)
    for slot = 1, 8 do
        local x, y = knob_pos(slot)
        local name, mark = unmark(labels[slot])
        if name ~= "" or values[slot] ~= 0 or (value_texts and value_texts[slot] ~= "") then
            local frame = values[slot] * 15 / 127 + 0.5
            frame = frame - frame % 1
            draw_image(18, 0x0221, x + 10, y, frame * 44, (skin - 1) * 44, 44, 44, IMAGE_WHITE)
            say(VALM, value_text(slot), ink, x - 21, y + 46, 106, 18)
            say(LBL, name, label, x - 21, y + 66, 106, 16)
            if mark == "warn" then symbol("warn", x + 53, y, WARN) end
        else
            draw_rect(x + 23, y + 21, 18, 2, label)
        end
        if slot == active + 1 then draw_rect(x + 16, y + 84, 32, 2, accent) end
    end
    if page_number > 0 then
        draw_rect(16, 238, 448, 1, label)
        local name = unmark(labels[active + 1] or "")
        if name ~= "" then say(STRIP, name .. "   " .. value_text(active + 1), ink, 16, 242, 324, 24) end
        say(ROWNUM, "PAGE " .. tostring(page_number) .. " / " .. tostring(page_count), label, 344, 244, 120, 20)
    end
end

local function draw_knobs()
    ensure_knobs()

    -- the title; on the performance page, play or stop drawn in place of "> " or "# "
    local t = title
    if page_kind == 1 then
        local mark = t:sub(1, 2)
        if mark == "> " then symbol("play", 14, 9, READY); t = t:sub(3)
        elseif mark == "# " then symbol("stop", 14, 10, GREY); t = t:sub(3) end
    end
    text_data.set(TITLE, { text = t, color = WHITE })
    draw_text(TITLE, 0, 5, 480, 22)

    for slot = 1, 8 do
        local x, y = knob_pos(slot)
        local name, mark = unmark(labels[slot])
        local is_active = (slot - 1) == active
        local sent = ""
        if value_texts ~= nil then sent = value_texts[slot] end
        if name == "" and sent == "" and values[slot] == 0 then
            -- nothing on this knob: its ring, barely there, and no number
            draw_image(18, KNOB_DECODED_ID, x, y, 0, 0, FRAME, FRAME, EMPTY)
        else
            if skin == 4 then
                local frame = math.floor(values[slot] * 23 / 127 + 0.5)
                draw_image(18, 0x0241, x - 8, y - 8, frame % 6 * 80, 272 + math.floor(frame / 6) * 80, 80, 80, IMAGE_WHITE)
            elseif skin ~= 0 then
                local frame = math.floor(values[slot] * 15 / 127 + 0.5)
                draw_image(18, 0x0221, x + 10, y + 8, frame * 44, (skin - 1) * 44, 44, 44, IMAGE_WHITE)
            else
            draw_image(18, KNOB_DECODED_ID, x, y, 0, FRAME * values[slot], FRAME, FRAME, is_active and ORANGE or DIM)
            end
            local text = value_text(slot)
            if text ~= "" then
                local box = VAL
                if #text > 6 then box = VALS elseif #text > 3 then box = VALM end
                text_data.set(box, { text = text, color = is_active and WHITE or GREY })
                draw_text(box, x - 4, y + 20, 72, 26)
            end
            text_data.set(LBL, { text = name, color = is_active and WHITE or DARK })
            draw_text(LBL, x - 8, y + 66, 80, 14)
            if mark == "warn" then symbol("warn", x + 52, y, WARN)
            elseif mark == "run" then symbol("run", x + 54, y + 1, READY)
            elseif mark == "wait" then symbol("wait", x + 54, y + 1, WHITE) end
        end
    end

    -- a control page's bottom strip: the knob turned last, larger, and which page this is
    if page_kind == 0 and page_number > 0 then
        draw_rect(16, 238, 448, 1, ROW)
        local name = unmark(labels[active + 1] or "")
        if name ~= "" then say(STRIP, name .. "   " .. value_text(active + 1), WHITE, 16, 242, 324, 24) end
        say(ROWNUM, "PAGE " .. tostring(page_number) .. " / " .. tostring(page_count), DIM, 344, 244, 120, 20)
    end
    -- the browser's: the sound under the cursor, its whole name and where it comes from
    if page_kind == 7 and browse_line ~= "" then
        draw_rect(16, 238, 448, 1, ROW)
        say(STRIP, browse_line, WHITE, 16, 242, 448, 24)
    end

    if page_kind == 1 then
        draw_beats()
        draw_held_notes()
    end
end

-- A laid-out control page (lay): each widget where the layout put it, in the page's own colours
-- and type. Kinds: 1 a dial, 2 a bar, 3 a value, 4 a label, 5 an envelope, 6 a pad, 7 a meter, 8 a divider. A dial's ring is an image, so it has
-- the size the skin's strip has and sits in the middle of its box; a bar is upright when its box
-- is taller than wide; text takes the largest of the page's sizes that fits the box. Like every
-- page here it draws each thing once, at its value, and never asks for a redraw.
local function draw_layout()
    for k = 1, #lay do
        local w = lay[k]
        local kind, x, y, wd, ht, name, flags, position, text = w[1], w[2], w[3], w[4], w[5], w[6], w[7], w[8], w[9]
        local is_active = flags % 2 == 1
        local assigned = flags % 4 >= 2
        local warn = flags % 8 >= 4
        if text == "" and assigned then text = tostring(position) end
        local ink = is_active and WHITE or GREY
        if kind == 4 then
            if ht >= 28 then say(CUEBIG, name, WHITE, x, y, wd, ht)
            elseif ht >= 20 then say(HEAD, name, WHITE, x, y, wd, ht)
            elseif ht >= 16 then say(ROWTXT, name, GREY, x, y, wd, ht)
            else say(SMALL, name, GREY, x, y, wd, ht) end
        elseif kind == 3 then
            local vh = ht
            if ht >= 40 and name ~= "" then vh = ht - 16 end
            local box = VALS
            if vh >= 44 then box = CUENUM elseif vh >= 26 then box = VAL elseif vh >= 18 then box = VALM end
            say(box, assigned and text or "-", assigned and WHITE or DIM, x, y, wd, vh)
            if vh < ht then say(LBL, name, GREY, x, y + vh, wd, 16) end
        elseif kind == 2 then
            if ht > wd then
                local th = ht
                if ht >= 60 then th = ht - 30 end
                local bw = math.max(4, math.min(16, wd - 8))
                local bx = x + math.floor((wd - bw) / 2)
                local fill = math.floor(th * position / 127)
                draw_rect(bx, y, bw, th, ROW)
                if assigned and fill > 0 then draw_rect(bx, y + th - fill, bw, fill, ORANGE) end
                if th < ht then
                    say(VALS, assigned and text or "-", ink, x, y + th + 1, wd, 14)
                    say(LBL, name, GREY, x, y + th + 15, wd, 14)
                end
            else
                local top = 0
                if ht >= 24 then
                    top = 14
                    say(SMALL, name, GREY, x, y, wd - 64, 14)
                    say(ROWNUM, assigned and text or "-", ink, x + wd - 64, y, 64, 14)
                end
                local fill = math.floor(wd * position / 127)
                draw_rect(x, y + top, wd, ht - top, ROW)
                if assigned and fill > 0 then draw_rect(x, y + top, fill, ht - top, ORANGE) end
            end
        elseif kind == 8 then
            -- A divider: a line along its longer side, through the middle of its box.
            if wd >= ht then draw_rect(x, y + math.floor(ht / 2) - 1, wd, 2, DIM)
            else draw_rect(x + math.floor(wd / 2) - 1, y, 2, ht, DIM) end
        elseif kind == 7 then
            -- A meter: left in the position, right in the text's one byte; upright when taller
            -- than wide. Near the top it turns the colour of a warning.
            local levels = { position, #text > 0 and text:byte(1) or position }
            if not assigned then levels = { 0, 0 } end
            if ht > wd then
                local th = ht
                -- Its name goes under it where the name fits: letters squeezed into a narrow meter read as nothing.
                if ht >= 60 and name ~= "" and wd >= #name * 6 then th = ht - 16 end
                local bw = math.max(2, math.min(8, math.floor((wd - 6) / 2)))
                local bx = x + math.floor((wd - bw * 2 - 2) / 2)
                for side = 0, 1 do
                    local fill = math.floor(th * levels[side + 1] / 127)
                    draw_rect(bx + side * (bw + 2), y, bw, th, ROW)
                    if fill > 0 then draw_rect(bx + side * (bw + 2), y + th - fill, bw, fill, levels[side + 1] >= 120 and WARN or READY) end
                end
                if th < ht then say(LBL, name, GREY, x, y + th + 1, wd, 14) end
            else
                local top = 0
                if ht >= 24 and name ~= "" then
                    top = 14
                    say(SMALL, name, GREY, x, y, wd, 14)
                end
                local bh = math.max(2, math.floor((ht - top - 2) / 2))
                for side = 0, 1 do
                    local fill = math.floor(wd * levels[side + 1] / 127)
                    draw_rect(x, y + top + side * (bh + 2), wd, bh, ROW)
                    if fill > 0 then draw_rect(x, y + top + side * (bh + 2), fill, bh, levels[side + 1] >= 120 and WARN or READY) end
                end
            end
        elseif kind == 6 then
            -- A pad's tile: filled while the pad is on, its name in the middle.
            local on = assigned and position >= 64
            draw_rect(x, y, wd, ht, on and ORANGE or ROW)
            if not on then outline(x, y, wd, ht, assigned and GREY or EMPTY) end
            say(ht >= 28 and ROWTXT or SMALL, name ~= "" and name or "-", on and BLACK or (assigned and WHITE or DIM), x + 2, y, wd - 4, ht)
        elseif kind == 5 then
            -- An envelope: attack, decay, sustain and release in the text's four bytes, drawn as
            -- the ADSR page draws its own, in this box.
            draw_rect(x, y, wd, ht, ROW)
            if assigned and #text >= 4 then
                local unit = math.floor((wd - 8) / 4)
                local base = y + ht - 5
                local reach = ht - 10
                if name ~= "" and ht >= 48 then reach = ht - 22 end
                local sustain = base - math.floor(reach * text:byte(3) / 127)
                local ends = { { 3 + math.floor((unit - 3) * text:byte(1) / 127), base - reach },
                               { 3 + math.floor((unit - 3) * text:byte(2) / 127), sustain },
                               { math.floor(unit * 0.7), sustain },
                               { 3 + math.floor((unit - 3) * text:byte(4) / 127), base } }
                local px, py = x + 4, base
                for i = 1, 4 do
                    local width, target = ends[i][1], ends[i][2]
                    for dx = 0, width - 1, 3 do
                        local step = math.min(3, width - dx)
                        local a = py + math.floor((target - py) * dx / width)
                        local b = py + math.floor((target - py) * (dx + step) / width)
                        draw_rect(px + dx, math.min(a, b), step, math.abs(a - b) + 2, ORANGE)
                    end
                    px, py = px + width, target
                end
            else
                say(SMALL, "A  D  S  R", DIM, x, y, wd, ht)
            end
            if name ~= "" and ht >= 48 then say(SMALL, name, GREY, x + 4, y + 2, wd - 8, 12) end
        elseif skin ~= 0 and skin ~= 4 then
            if assigned then
                local frame = math.floor(position * 15 / 127 + 0.5)
                draw_image(18, 0x0221, x + math.floor((wd - 44) / 2), y, frame * 44, (skin - 1) * 44, 44, 44, IMAGE_WHITE)
                say(VALM, text, ink, x, y + 46, wd, 18)
                say(LBL, name, GREY, x, y + 64, wd, 16)
            else
                draw_rect(x + math.floor(wd / 2) - 9, y + 21, 18, 2, GREY)
            end
        else
            ensure_knobs()
            local dx = x + math.floor((wd - FRAME) / 2)
            if not assigned then
                draw_image(18, KNOB_DECODED_ID, dx, y, 0, 0, FRAME, FRAME, EMPTY)
            else
                if skin == 4 then
                    local frame = math.floor(position * 23 / 127 + 0.5)
                    draw_image(18, 0x0241, dx - 8, y - 8, frame % 6 * 80, 272 + math.floor(frame / 6) * 80, 80, 80, IMAGE_WHITE)
                else
                    draw_image(18, KNOB_DECODED_ID, dx, y, 0, FRAME * position, FRAME, FRAME, is_active and ORANGE or DIM)
                end
                local box = VAL
                if #text > 6 then box = VALS elseif #text > 3 then box = VALM end
                say(box, text, ink, dx - 4, y + 20, 72, 26)
                say(LBL, name, is_active and WHITE or GREY, x, y + 66, wd, 14)
            end
        end
        if warn then symbol("warn", x + wd - 13, y, WARN) end
    end
end

local rack_screen = {}
function set_rack(args)
    page_kind = 10
    rack_screen.cursor = get_byte(args, 0) + 1
    local count = get_byte(args, 1)
    local i = 2
    rack_screen.title, i = read_string(args, i)
    rack_screen.position, i = read_string(args, i)
    rack_screen.rows = {}
    for r = 1, count do
        local row = {}
        row.instrument, i = read_string(args, i)
        row.preset, i = read_string(args, i)
        rack_screen.rows[r] = row
    end
    rack_screen.path = i < #args and read_string(args, i) or ""
end

function set_presets(args)
    set_rack(args)
    page_kind = 11
end

local function draw_rack()
    local presets = page_kind == 11
    local neon = skin == 4
    local ink, dim, accent = WHITE, GREY, ORANGE
    if neon then
        ink, dim, accent = skins[4][2], skins[4][3], skins[4][4]
        draw_rect(0, 0, 480, 272, skins[4][1])
        draw_image(18, 0x0241, 0, 0, 0, 0, 480, 24, IMAGE_WHITE)
        draw_image(18, 0x0241, 0, 249, 0, 252, 480, 20, IMAGE_WHITE)
        say(HEAD, rack_screen.title, ink, 12, 0, 354, 22)
        say(ROWNUM, rack_screen.position, dim, 366, 0, 100, 22)
    else
        title_bar(rack_screen.title, rack_screen.position)
    end
    if #rack_screen.rows == 0 then say(ROWTXT, presets and "No presets for this part" or "No parts in rack", dim, 10, 48, 450, 24) end
    for r, row in ipairs(rack_screen.rows) do
        local y = 36 + (r - 1) * 38
        if neon then
            draw_rect(6, y, 468, 35, 0xFF28516A)
            draw_rect(7, y + 1, 466, 33, 0xFF142337)
        end
        if r == rack_screen.cursor then
            draw_rect(6, y + 1, 468, 33, neon and 0xFF21465C or ROW)
            draw_rect(4, y, 3, 36, accent)
        end
        say(ROWTXT, row.instrument, ink, 12, y + 7, presets and 365 or 215, 24)
        say(ROWTXT, row.preset, neon and presets and row.preset == "Loaded" and accent or dim, presets and 386 or 230, y + 7, presets and 86 or 240, 24)
    end
    if presets then say(SMALL, rack_screen.path, dim, 8, 228, 464, 18) end
    say(SMALL, presets and "PRESS: OPEN/LOAD    LEFT: BACK    BROWSE: MENU" or "UP/DOWN OR DIAL: BROWSE     PRESS DIAL: SELECT     CONTROL: BACK", dim, 8, 250, 464, 16)
end

local footer_slots = {
    [2] = { "Song", "", "", "", "", "", "", "Recheck" },
    [3] = { "Part", "Low key", "High key", "Transp.", "Low vel", "High vel" },
    [4] = { "Pick", "Reach", "Kind", "Keep" },
    [5] = { "Song", "Section" },
    [6] = { "Listen", "Change", "Put back", "History" }
}

local function draw_stage_footer()
    -- CUE puts the song's tracks there, over the pads that take them
    if page_kind == 5 and cue.current > 0 and #cue.tracks > 0 then return end
    local cells = footer_slots[page_kind]
    draw_rect(0, 248, 480, 24, BLACK)
    for i = 1, #cells do
        if cells[i] ~= "" then
            local x = 4 + (i - 1) * 59
            draw_rect(x, 249, 57, 21, ROW)
            say(SMALL, cells[i], WHITE, x + 2, 251, 54, 16)
        end
    end
end

local graphic = ""
local eq_names = {
 [4]={"120","450","2.2k","6.5k"},
 [8]={"63","125","250","500","1k","2k","4k","8k"},
 [16]={"25","40","63","100","160","250","400","630","1k","1.6k","2.5k","4k","6.3k","10k","12.5k","16k"},
 [32]={"16","20","25","32","40","50","63","80","100","125","160","200","250","315","400","500","630","800","1k","1.25k","1.6k","2k","2.5k","3.15k","4k","5k","6.3k","8k","10k","12.5k","16k","20k"}
}
local graphic_presets = {"Flat","Warm","Presence","User 1","User 2","4 bands","8 bands","16 bands","32 bands"}
function set_graphic_eq(args)
    graphic = args
    page_kind = 14
end

local function draw_graphic_eq()
    local selected = get_byte(graphic,0)
    local on = get_byte(graphic,1) == 1
    local pickup = get_byte(graphic,2)
    local preset = graphic_presets[get_byte(graphic,3)] or "Custom"
    local menu = get_byte(graphic,4)
    local accent = role(12, ORANGE)
    if skin == 4 then
        draw_rect(0,0,480,272,0xFF071725)
        draw_image(18,0x0241,0,0,0,0,480,24,IMAGE_WHITE)
        draw_image(18,0x0241,0,250,0,252,480,20,IMAGE_WHITE)
    end
    local count=get_byte(graphic,13)
    if not eq_names[count] then count=8 end
    local bank=get_byte(graphic,14)
    local visible=math.min(8,count)
    local title=count .. " bands   Bank " .. (bank+1) .. "/" .. math.ceil(count/8)
    say(HEAD,menu > 0 and "Master EQ" or title,WHITE,8,1,270,23)
    say(ROWNUM,(on and "On  " or "BYPASSED  ") .. preset,accent,275,2,200,22)
    if menu > 0 then
        local first=math.min(5,math.max(1,menu-2))
        for i=first,first+4 do
            local y=31+(i-first)*40
            if i==menu then draw_rect(8,y,464,36,ROW); draw_rect(8,y,3,36,accent) end
            say(ROWTXT,graphic_presets[i],i==menu and accent or WHITE,18,y+6,445,25)
        end
        say(SMALL,"Turn dial to browse   Press to select   Left to cancel",GREY,10,250,462,17)
        return
    end
    local w=math.floor(438/count)
    for i=0,count-1 do
        local x=34+i*w
        local active=math.floor(i/8)==bank
        draw_rect(x,25,w-1,21,active and ROW or role(8, 0xFF172733))
        draw_rect(x,43-math.floor(get_byte(graphic,15+i)*0.33),w-1,2,active and accent or GREY)
    end
    local strip=math.floor(440/visible)
    for i=0,visible-1 do
        local x=34+i*strip
        if skin==4 then
            if visible==4 then draw_rect(x,48,strip-2,191,ROW) end
            draw_image(18,0x0241,x,48,0,592,53,87,IMAGE_WHITE)
            draw_image(18,0x0241,x,135,56,592,53,104,IMAGE_WHITE)
        else draw_rect(x,48,strip-2,191,ROW) end
    end
    for i=0,4 do
        local y=55+i*36
        say(SMALL,tostring(12-i*6),GREY,1,y-8,30,16)
        draw_rect(34,y,438,1,i==2 and role(11, 0xFF85A6B8) or role(6, 0xFF334A58))
    end
    for i=0,visible-1 do
        local x=34+i*strip
        local gain=(get_byte(graphic,5+i)-24)/2
        local y=127-math.floor(gain*6+0.5)
        draw_rect(x+4,y-4,strip-10,8,role(10, 0xFF267595))
        draw_rect(x+6,y-2,strip-14,2,accent)
        say(SMALL,eq_names[count][bank*8+i+1],i==selected and accent or WHITE,x,217,strip-2,18)
        if i==selected then
            draw_rect(x,48,strip-2,2,accent); draw_rect(x,237,strip-2,2,accent)
            draw_rect(x,48,2,190,accent); draw_rect(x+strip-4,48,2,190,accent)
            local detail="F" .. (i+1) .. "    " .. eq_names[count][bank*8+i+1] .. " Hz    " .. (gain>0 and "+" or "") .. gain .. " dB"
            say(VALM,detail,WHITE,7,247,245,24)
        end
    end
    local hint=pickup==0 and "Pickup: lower fader" or pickup==2 and "Pickup: raise fader" or "Dial: EQ menu"
    say(SMALL,hint,accent,257,249,211,19)
end

function set_eq(args)
    set_labels(args)
    page_kind = 12
end

local response_plot, module_trace = nil, nil
function set_module(args)
    set_labels(args)
    page_kind=20
    module_pads={}
    local i=0
    for n=1,9 do i=i+get_byte(args,i)+1 end
    while i < #args and #module_pads<8 do
        local name,j=read_string(args,i)
        module_pads[#module_pads+1]={name=name,on=get_byte(args,j)%2==1,hint=get_byte(args,j)>=2}
        i=j+1
    end
    response_plot,module_trace=nil,nil
    if (title=="VELOCITY" or title=="EXPRESSION") and i+36<=#args then
        response_plot={}
        for n=1,36 do response_plot[n]=get_byte(args,i+n-1) end
    elseif i+3<=#args and get_byte(args,i)==84 then
        module_trace={{},{}}
        i=i+1
        for lane=1,2 do
            local count=get_byte(args,i)
            i=i+1
            for n=1,count do
                if i+5>#args then break end
                module_trace[lane][n]={get_byte(args,i),get_byte(args,i+1),get_byte(args,i+2),get_byte(args,i+3),get_byte(args,i+4)}
                i=i+5
            end
        end
        module_trace.keys={}
        if title=="KEY" then
            for pc=0,11 do module_trace.keys[pc]=i+pc<#args and get_byte(args,i+pc)==1 end
        elseif title=="LATCH" then
            while i<#args do module_trace.keys[get_byte(args,i)]=true; i=i+1 end
        end
    end
end

local function draw_module_keyboard(trace,latch)
    local incoming,outgoing=trace[1][#trace[1]],trace[2][#trace[2]]
    local lo,hi=128,-1
    for n=0,127 do
        if (latch and trace.keys[n]) or (not latch and ((incoming and incoming[3]==n) or (outgoing and outgoing[3]==n))) then
            lo=math.min(lo,n); hi=math.max(hi,n)
        end
    end
    local first=lo==128 and 48 or 12*math.floor(lo/12)
    local last=math.min(127,math.max(first+23,hi))
    local whites=0
    for n=first,last do if not is_black(n%12) then whites=whites+1 end end
    local width=math.floor(462/whites)
    for pass=0,1 do
        local w=0
        for n=first,last do
            local black=is_black(n%12)
            if black==(pass==1) then
                local x=8+w*width-(black and math.floor(width/3) or 0)
                local c=black and role(16,BLACK) or role(15,WHITE)
                if latch and trace.keys[n] then c=ORANGE end
                if not latch and incoming and incoming[3]==n then c=ORANGE end
                if not latch and outgoing and outgoing[3]==n then c=READY end
                local span=math.max(1,black and math.floor(width*2/3) or width-1)
                draw_rect(x,145,span,black and 23 or 39,c)
                if not latch and trace.keys[n%12] then draw_rect(x,black and 165 or 181,span,3,role(12,ORANGE)) end
            end
            if not black then w=w+1 end
        end
    end
    local label=latch and "Held notes" or "Scale"
    if not latch and incoming then label=label.."   In "..note_name(incoming[3]) end
    if not latch and outgoing then label=label.."   Last out "..note_name(outgoing[3]) end
    say(SMALL,label,WHITE,8,122,462,21)
end

local function draw_expression_channels(trace)
    for lane=1,2 do
        local values={}
        for _,e in ipairs(trace[lane]) do values[e[5]]=e[3] end
        local y=123+(lane-1)*32
        say(SMALL,lane==1 and "IN" or "OUT",GREY,7,y+4,36,20)
        for ch=1,16 do
            local x=46+(ch-1)*27
            local value=values[ch]
            draw_rect(x,y+3,24,25,ROW)
            if value then draw_rect(x,y+26-math.floor(value*22/127),24,2+math.floor(value*22/127),lane==1 and GREY or ORANGE) end
            say(SMALL,tostring(ch),WHITE,x,y+4,24,21)
        end
    end
end

function draw_midi_module()
    title_bar(title,"")
    local compact=response_plot or module_trace
    for n=1,8 do
        local label=labels[n]
        local split=label:find("|",1,true)
        if split then
            local x=6+((n-1)%4)*118
            local y=n<5 and 32 or (compact and 78 or 101)
            panel(x,y,113,compact and 43 or 64,ROW)
            say(SMALL,label:sub(1,split-1),GREY,x+3,y+2,108,18)
            say(VALM,label:sub(split+1),WHITE,x+3,y+(compact and 17 or 27),108,compact and 24 or 29)
        end
        local pad=module_pads[n]
        if pad and pad.name~="" then
            local x=4+(n-1)*59
            panel(x,189,56,43,pad.on and READY or ROW)
            if pad.hint then
                for dash=0,6 do draw_rect(x+2+dash*8,190,4,2,ORANGE);draw_rect(x+2+dash*8,229,4,2,ORANGE) end
            end
            say(SMALL,pad.name,pad.on and role(17,BLACK) or WHITE,x+1,200,54,20)
        end
    end
    if module_trace and (title=="KEY" or title=="LATCH") then
        draw_module_keyboard(module_trace,title=="LATCH")
    elseif module_trace and title=="MPE" then
        draw_expression_channels(module_trace)
    elseif module_trace then
        local low,high=127,0
        for lane=1,2 do
            for _,e in ipairs(module_trace[lane]) do low=math.min(low,e[3]); high=math.max(high,e[3]) end
        end
        if title=="MPE" then low,high=0,127 end
        if high<=low then low,high=low-1,low+1 end
        for lane=1,2 do
            local y=124+(lane-1)*31
            panel(6,y,468,29,ROW)
            say(SMALL,lane==1 and "IN" or "OUT",GREY,10,y+3,36,22)
            for _,e in ipairs(module_trace[lane]) do
                local x=51+math.floor(e[1]*3.25)
                local row=y+22-math.floor((e[3]-low)*17/(high-low))
                draw_rect(x,row,math.max(3,math.floor((e[2]-e[1])*3.25)),2+math.floor(e[4]/43),lane==1 and GREY or ORANGE)
            end
        end
    elseif response_plot then
        panel(6,124,468,62,ROW)
        for n=1,32 do
            local y=179-math.floor(response_plot[n]*50/127)
            local next_y=179-math.floor(response_plot[n+1]*50/127)
            draw_rect(12+(n-1)*10,y,10,2,ORANGE)
            draw_rect(21+(n-1)*10,math.min(y,next_y),2,math.abs(y-next_y)+2,ORANGE)
        end
        if response_plot[34]==1 then
            local input,output=response_plot[35],response_plot[36]
            outline(10+math.floor(input*320/127),176-math.floor(output*50/127),7,7,WHITE)
            say(SMALL,"IN  "..input,WHITE,344,130,120,22)
            say(SMALL,"OUT  "..output,WHITE,344,153,120,22)
        end
    end
    say(SMALL,"DIAL: MODULE    LEFT/RIGHT: PAGE",GREY,8,250,464,18)
end

-- One of HoSTage's own effects: a picture of what it does, its pads, and its settings over the
-- eight knobs. The host works the picture out (Ctrl49EffectPage.h has the bytes), so every effect
-- is drawn by the same few shapes; places in it run 0 to 250.
local effect_page = nil
function set_effect(args)
    set_labels(args)
    page_kind = 22
    local e = { pads = {}, at = {}, rules = {}, marks = {}, line = {}, dots = {}, bars = {} }
    local i = 0
    for n = 1, 9 do i = i + get_byte(args, i) + 1 end
    local function byte() i = i + 1; return get_byte(args, i - 1) end
    local function word() local w; w, i = read_string(args, i); return w end
    for n = 1, 8 do e.at[n] = byte() end
    e.right = word()
    e.on = byte() == 1
    for n = 1, byte() do e.pads[n] = { name = word(), on = byte() == 1 } end
    for n = 1, byte() do e.rules[n] = { byte(), word() } end
    for n = 1, byte() do e.marks[n] = { byte(), word() } end
    e.limit = byte()
    for n = 1, byte() do e.line[n] = byte() end
    for n = 1, byte() do e.dots[n] = { byte(), byte() } end
    for n = 1, byte() do e.bars[n] = { byte(), byte(), byte() } end
    e.tail = { byte(), byte(), byte() }
    effect_page = e
end

local function draw_effect()
    local e = effect_page
    local left, top, wide, high = 32, 29, 440, 112
    local accent = e.on and role(12, ORANGE) or DIM
    local soft = role(10, DIM)
    local function px(v) return left + math.floor(v * (wide - 1) / 250 + 0.5) end
    local function py(v) return top + high - 1 - math.floor(v * (high - 1) / 250 + 0.5) end
    title_bar(title, e.right)
    draw_rect(left, top, wide, high, ROW)
    for _, r in ipairs(e.rules) do
        draw_rect(left, py(r[1]), wide, 1, role(11, DARK))
        say(SMALL, r[2], GREY, 4, py(r[1]) - 8, 27, 16)
    end
    for _, m in ipairs(e.marks) do
        draw_rect(px(m[1]), top, 1, high, role(11, DARK))
        say(LBL, m[2], GREY, math.min(px(m[1]) - 25, 480 - 52), top + high + 1, 50, 15)
    end
    -- A tail: one column a pixel, the whole of it dim and the highs, which go first, bright.
    if e.tail[2] > 0 then
        local from, whole, bright = px(e.tail[1]), px(e.tail[2]), px(e.tail[3])
        local middle = top + math.floor(high / 2)
        for pass, stop in ipairs({ whole, bright }) do
            for x = from, stop - 1, 2 do
                local h = math.floor((high / 2 - 3) * (stop - x) / math.max(1, stop - from))
                draw_rect(x, middle - h, 2, h * 2 + 1, pass == 1 and soft or accent)
            end
        end
    end
    if #e.bars > 0 then draw_rect(left, py(125), wide, 1, soft) end
    for _, b in ipairs(e.bars) do draw_rect(px(b[1]) - 2, py(b[2]), 5, math.max(1, py(b[3]) - py(b[2])), accent) end
    if e.limit <= 250 then draw_rect(px(e.limit), top, 1, high, READY) end
    local count = #e.line
    for n = 1, count - 1 do
        local x, nx = px((n - 1) * 250 / (count - 1)), px(n * 250 / (count - 1))
        local y, ny = py(e.line[n]), py(e.line[n + 1])
        for c = x, nx - 1 do
            local a = y + math.floor((ny - y) * (c - x) / (nx - x) + 0.5)
            local b = y + math.floor((ny - y) * (c + 1 - x) / (nx - x) + 0.5)
            draw_rect(c, math.min(a, b) - 1, 1, math.abs(a - b) + 2, accent)
        end
    end
    for _, d in ipairs(e.dots) do draw_rect(px(d[1]) - 3, py(d[2]) - 3, 7, 7, WHITE) end
    for n = 1, 8 do
        local x = 4 + (n - 1) * 59
        local pad = e.pads[n]
        if pad and pad.name ~= "" then
            panel(x, 160, 57, 23, pad.on and READY or ROW)
            say(LBL, pad.name, pad.on and role(17, BLACK) or WHITE, x, 160, 57, 23)
        end
        local split = labels[n]:find("|", 1, true)
        if split then
            local text = labels[n]:sub(split + 1)
            panel(x, 188, 57, 56, ROW)
            say(LBL, labels[n]:sub(1, split - 1), GREY, x, 190, 57, 17)
            say(#text > 7 and VALS or VALM, text, WHITE, x, 208, 57, 22)
            draw_rect(x + 5, 234, 47, 4, role(8, EMPTY))
            draw_rect(x + 5, 234, math.floor(e.at[n] * 47 / 127), 4, accent)
        end
    end
    say(SMALL, "DIAL: NEXT BLOCK    LEFT/RIGHT: PAGE", GREY, 8, 251, 464, 17)
end

function set_chain(args)
    set_labels(args)
    page_kind = 19
    local i = 0
    for n = 1, 9 do i = i + get_byte(args,i) + 1 end
    chain_plot = nil
    if #args < i + 123 then return end
    chain_plot = {step=get_byte(args,i), low=get_byte(args,i+1), play=get_byte(args,i+2)-1, rows={}, sounding={}}
    i=i+3
    for n=1,16 do
        chain_plot.rows[n]={pitch=get_byte(args,i), velocity=get_byte(args,i+1), chance=get_byte(args,i+2),
                          octave=get_byte(args,i+3)-10, hits=get_byte(args,i+4), kind=get_byte(args,i+5)}
        i=i+6
    end
    for n=1,24 do chain_plot.sounding[n]=get_byte(args,i+n-1) end
    i=i+24
    if #args < i+4 then return end
    local d=chain_plot
    d.gate=get_byte(args,i)
    d.accent=get_byte(args,i+1)
    d.phase=get_byte(args,i+2)
    local count=get_byte(args,i+3)
    i=i+4
    d.held={}; d.played={}; d.walk={}
    for n=1,count do d.held[get_byte(args,i)]=true; i=i+1 end
    for n=0,15 do
        local bits=get_byte(args,i+n)
        for bit=0,7 do d.played[n*8+bit]=math.floor(bits/2^bit)%2==1 end
    end
    i=i+16
    for n=1,math.min(32,#args-i) do d.walk[n]=get_byte(args,i+n-1) end
end

local function chain_keys(d,y)
    local root=48
    for n=0,127 do if d.held[n] or d.played[n] then root=math.min(91,math.floor(n/12)*12); break end end
    local whites=0
    for n=root,math.min(127,root+35) do
        if not is_black(n%12) then
            local c=d.played[n] and READY or d.held[n] and role(12,ORANGE) or role(15,WHITE)
            draw_rect(7+whites*22,y,21,19,c); whites=whites+1
        end
    end
    whites=0
    for n=root,math.min(127,root+35) do
        if is_black(n%12) then
            local c=d.played[n] and READY or d.held[n] and role(12,ORANGE) or role(16,BLACK)
            draw_rect(1+whites*22,y,12,11,c)
        else whites=whites+1 end
    end
end

local function chain_contour(d,motion)
    local count=motion and 32 or 16
    local w=math.floor(466/count)
    local low,high=127,0
    for n=1,count do
        local p=d.walk[n] or 128
        if p<128 then low=math.min(low,p);high=math.max(high,p) end
    end
    local lastY=nil
    for n=1,count do
        local row=d.rows[(d.phase+n-1)%16+1]
        local x=8+(n-1)*w
        draw_rect(x,34,1,84,n%4==1 and role(11,DARK) or role(6,ROW))
        local p=d.walk[n] or 128
        if p<128 then
            local y=82-math.floor(41*(p-low)/math.max(1,high-low))
            local colour=row.kind==1 and role(14,ORANGE) or row.kind==2 and WHITE or role(12,READY)
            if motion then
                if lastY then draw_rect(x,math.min(y,lastY),1,math.abs(y-lastY)+1,colour) end
                draw_rect(x,y,w,3,colour)
            else
                local hits=math.max(1,row.hits)
                local hitW=math.max(1,math.floor(w/hits))
                for hit=0,hits-1 do draw_rect(x+hit*hitW,y,math.max(1,math.floor(hitW*d.gate/100)),2+math.floor(row.velocity/28),colour) end
            end
            lastY=y
        elseif row.kind==3 and lastY then draw_rect(x,lastY,w,2,WHITE)
        elseif row.chance<100 and row.velocity>0 then
            for dot=0,2 do draw_rect(x+dot*math.floor(w/3),102,2,2,DIM) end
        end
    end
    if low>high then say(HEAD,"Hold keys to see the walk",GREY,30,60,420,24) end
    chain_keys(d,124)
    local now=""
    for n=0,127 do if d.played[n] then now=now.." "..note_name(n) end end
    say(SMALL,"NOW"..now.."    STEP "..(d.play+1),GREY,8,150,464,22)
end

function draw_chain_module()
    title_bar(title,"")
    local data=chain_plot
    if not data then return end
    local isnotes=title:find("NOTES",1,true)
    local lane=title:find("VELOCITY",1,true) or title:find("OCTAVE",1,true)
               or title:find("CHANCE",1,true) or title:find("STEPS",1,true)
    local count=lane and 8 or 16
    local base=lane and math.floor(data.step%16/8)*8 or 0
    local left=isnotes and 38 or 6
    local width=math.floor((476-left)/count)
    local contour=data.walk and (title:find("PLAY",1,true) or title:find("MOTION",1,true))
    if contour then
        chain_contour(data,title:find("MOTION",1,true))
    else
    if isnotes then
        for i=0,23 do
            local pitch=data.low+i
            local pc=pitch%12
            local black=pc==1 or pc==3 or pc==6 or pc==8 or pc==10
            local y=34+(23-i)*5
            draw_rect(4,y,black and 20 or 29,4,data.sounding[i+1]==1 and ORANGE or black and role(16,GREY) or role(15,WHITE))
            if pc==0 then draw_rect(left,y+4,435,1,DARK) end
        end
    end
    for n=1,count do
        local row=data.rows[base+n]
        local x=left+(n-1)*width
        local at=math.floor(data.step/16)*16+base+n-1
        if not isnotes then draw_rect(x,34,width-2,119,ROW) end
        if isnotes then
            if row.pitch<128 and row.velocity>0 then
                local offset=math.max(0,math.min(23,row.pitch-data.low))
                local outside=row.pitch<data.low or row.pitch>data.low+23
                draw_rect(x+2,34+(23-offset)*5,width-4,4,outside and GREY or ORANGE)
            end
        elseif title:find("CHANCE",1,true) then
            for dot=1,10 do
                local lit=row.chance>=(dot*10-5)
                draw_rect(x+6,146-dot*10,width-14,5,lit and role(12,READY) or DARK)
            end
        elseif title:find("OCTAVE",1,true) then
            local centre=94
            draw_rect(x,centre,width-2,1,role(11,GREY))
            local extent=math.min(54,math.abs(row.octave)*5)
            draw_rect(x+5,row.octave>=0 and centre-extent or centre,width-12,math.max(2,extent),role(12,READY))
            say(SMALL,tostring(row.octave),WHITE,x,128,width-2,16)
        else
            local fraction=row.velocity/127
            if title:find("CHANCE",1,true) then fraction=row.chance/100 end
            if title:find("OCTAVE",1,true) then fraction=(row.octave+10)/20 end
            local height=math.floor(95*fraction)
            local colour=row.kind==1 and role(14,ORANGE) or row.kind==2 and WHITE or READY
            for hit=1,row.hits do
                local w=math.floor((width-4)/row.hits)
                if height>0 then draw_rect(x+2+(hit-1)*w,149-height,math.max(1,w-1),height,colour) end
            end
            if row.kind==3 then draw_rect(x,95,width,3,WHITE) end
        end
        if at==data.step then outline(x,33,width-1,122,ORANGE) end
        if at==data.play then draw_rect(x,156,width-1,3,READY) end
        say(SMALL,tostring(at+1),GREY,x,161,width,16)
    end
    end
    for n=1,8 do
        local split=labels[n]:find("|",1,true)
        if split then
            local x=4+(n-1)%4*118
            local y=n<=4 and 182 or 214
            say(SMALL,labels[n]:sub(1,split-1),GREY,x,y,112,15)
            say(SMALL,labels[n]:sub(split+1),WHITE,x,y+14,112,17)
        end
    end
    say(SMALL,"LEFT/RIGHT: PAGE    UP/DOWN: STEP BANK",GREY,8,250,460,18)
end

function set_help(args)
    set_labels(args)
    page_kind = 13
end

local function draw_eq()
    title_bar(title, "")
    for i = 1, 8 do
        local line = labels[i]
        local separator = line:find("|", 1, true)
        if separator then
            local x = 8 + (i - 1) % 4 * 118
            local y = i <= 4 and 34 or 140
            draw_rect(x, y, 110, 96, ROW)
            say(SMALL, line:sub(1, separator - 1), GREY, x + 4, y + 8, 102, 18)
            say(VALM, line:sub(separator + 1), WHITE, x + 3, y + 36, 104, 30)
        end
    end
    say(SMALL, "CURSORS: BAND   SHIFT+SETUP: HELP", GREY, 10, 252, 460, 16)
end

function set_build_kit(args)
    set_labels(args)
    page_kind = 21
end

local function draw_build_kit()
    local kind = title:match("^[A-Z]+") or ""
    local mark=title:find("~",1,true)
    title_bar(mark and title:sub(1,mark-1) or title,"")
    if mark then
        for i=1,#title-mark do
            local h=math.max(1,(title:byte(mark+i)-65)*1.1)
            draw_rect(8+(i-1)*14,55-h,12,2*h,role(13,ORANGE))
        end
    end
    local hints = { DRUMS="Pads: steps   E3: strength   E4: chance   E5: repeat", KIT="Pads: play   E4: mode   E5: rate   E6: full", PATTERN="Pads 1-4: variation   5: fill   6: Euclid   7: play   8: double",
        LINE="Pads: steps   E2: pitch   E3: accent   E4: slide", GROOVE="E2: bars   Pad 8: keep", BEATBOX="Pads: 1 teach   2 record   3 keep   4 cancel", STEPS="Pads: steps   E2: step   E3: value   E4: shape",
        DUCK="E2: target   E3: depth   E4: attack   E5: hold", ENERGY="E2: density   E3: lines   Pad 8: keep", SAMPLES="Pads: hear sample   E1: select   E2/E3: trim", KEYS="Pads: hear sample   E2: root   E3/E4: key range" }
    for i=1,8 do
        local line=labels[i] or ""
        local split=line:find("|",1,true)
        if split then
            local key,value=line:sub(1,split-1),line:sub(split+1)
            local x,y=8+((i-1)%4)*117,36+math.floor((i-1)/4)*99
            if mark then y=86+math.floor((i-1)/4)*73 end
            panel(x,y,112,mark and 67 or 90,ROW)
            if kind=="DRUMS" then
                say(VALM,key,WHITE,x+5,y+5,100,28)
                panel(x+8,y+45,96,28,value=="Hit" and role(13,ORANGE) or DARK)
            else
                draw_rect(x,y,112,3,kind=="KIT" and role(13,ORANGE) or role(12,DIM))
                say(SMALL,key,GREY,x+5,y+9,102,22)
                say(VALM,value,WHITE,x+5,y+35,102,43)
            end
        end
    end
    say(SMALL,hints[kind] or "",GREY,9,246,462,20)
end

function set_practice(args)
    set_labels(args)
    page_kind = 15
end

function set_linecheck(args)
    set_labels(args)
    page_kind = 16
end

local function draw_linecheck()
    title_bar(title, labels[1])
    say(SMALL, labels[2], GREY, 12, 36, 235, 22)
    say(VALM, labels[3], WHITE, 12, 66, 455, 32)
    draw_rect(8, 106, 462, 62, ROW)
    say(VALM, labels[4], WHITE, 15, 115, 168, 33)
    say(VALM, labels[5], WHITE, 185, 115, 155, 33)
    say(SMALL, labels[6], ORANGE, 345, 122, 112, 25)
    say(SMALL, labels[7], WHITE, 12, 180, 460, 22)
    say(SMALL, labels[8], GREY, 12, 207, 460, 22)
    say(SMALL, "1 OK   2 IDENT   3 SKIP   4 AGAIN   5 BACK", GREY, 8, 246, 466, 22)
end

local function draw_practice()
    title_bar(title, labels[6])
    say(SMALL, "NEXT NOTES", GREY, 10, 35, 110, 22)
    local x = 10
    for n in labels[7]:gmatch("%S+") do
        draw_rect(x, 63, 53, 44, x == 10 and ORANGE or ROW)
        say(VALM, n, WHITE, x + 3, 70, 47, 29)
        x = x + 57
    end
    say(SMALL, "LAST RUN", GREY, 10, 117, 95, 21)
    say(VALM, labels[8], WHITE, 105, 112, 300, 30)
    local names = {"TEMPO", "FROM", "TO", "COUNT-IN", "RIG"}
    for i = 1, 5 do
        x = 8 + (i-1)*93
        draw_rect(x, 154, 89, 66, ROW)
        say(SMALL, names[i], GREY, x+3, 158, 83, 18)
        say(VALM, labels[i], WHITE, x+3, 181, 83, 28)
    end
    say(SMALL, "1 PLAY   2 RESTART   3 WAIT   4 LOOP", WHITE, 8, 225, 464, 21)
    say(SMALL, "5 LEFT   6 RIGHT   7 BOTH   8 BACK", GREY, 8, 248, 464, 21)
end

local function draw_help()
    title_bar(title, "")
    for i = 1, 8 do
        say(ROWTXT, labels[i], WHITE, 12, 30 + (i - 1) * 27, 456, 25)
    end
end

function draw(args)
    if not initialized then init("") end

    draw_rect(0, 0, 480, 272, BLACK)
    draw_rect(0, 0, 480, 3, ORANGE)

    if mode == 0 then
        draw_splash()
        return
    end

    if page_kind == 22 then draw_effect(); return end
    if page_kind == 21 then draw_build_kit(); return end
    if page_kind == 18 then draw_feedback(); return end
    if page_kind == 17 then draw_channel(); return end
    if page_kind == 16 then draw_linecheck(); return end
    if page_kind == 15 then draw_practice(); return end
    if page_kind == 14 then draw_graphic_eq(); return end
    if page_kind == 20 then draw_midi_module(); return end
    if page_kind == 19 then draw_chain_module(); return end
    if page_kind == 12 then draw_eq(); return end
    if page_kind == 13 then draw_help(); return end
    if page_kind == 10 or page_kind == 11 then draw_rack() return end
    if page_kind == 2 then
        draw_check()
        draw_stage_footer()
        return
    end
    if page_kind == 3 then
        draw_layers()
        draw_stage_footer()
        return
    end
    if page_kind == 4 then
        draw_discover()
        draw_stage_footer()
        return
    end
    if page_kind == 5 then
        draw_cue()
        draw_stage_footer()
        return
    end
    if page_kind == 6 then
        draw_changes()
        draw_stage_footer()
        return
    end
    if page_kind == 8 then
        draw_meters()
        return
    end
    if page_kind == 9 then
        draw_live()
        return
    end

    if page_kind == 0 and lay ~= nil then draw_layout(); return end
    if page_kind == 0 and envelope_layout then draw_envelope(); return end
    if page_kind == 0 and skin ~= 0 then draw_skinned_controls() else draw_knobs() end
end
