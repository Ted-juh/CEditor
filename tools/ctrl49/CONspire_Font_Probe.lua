-- Font probe: which of the sixteen font faces does this keyboard really have?
--
-- text_data's `font` indexes sixteen Aileron faces in alphabetical order (read from the Akai
-- ADVANCE firmware; tools/ctrl49/README.md). The asset probe found only four fonts (asset type 15)
-- on the CTRL49, so most indexes cannot have a face of their own. This page lists which type-15 ids
-- answer valid and writes one sample line in each of the sixteen indexes, so the screen shows which
-- faces exist and what a missing one falls back to.
--
-- Result on the CTRL49 (2026-11-24): all sixteen lines came out as different faces, while the top
-- line listed only id 8. asset_get_valid is not a presence test (see the CAUTION in
-- CONspire_Asset_Probe.lua); the drawn lines are the answer.
--
-- READ-ONLY: it asks asset_get_valid and draws text, nothing else. Run with
-- Start_CTRL49_Font_Probe.cmd (HoSTage/CONspire, VIP and the DAW closed).

local BLACK  = 0xFF07090D
local ORANGE = 0xFFFF9408
local WHITE  = 0xFFFFFFFF
local GREY   = 0xFF5A6B82

local FACES = {
    [0] = "Black", "Black Italic", "Bold", "Bold Italic", "Heavy", "Heavy Italic", "Italic",
    "Light", "Light Italic", "Regular", "SemiBold", "SemiBold Italic", "Thin", "Thin Italic",
    "UltraLight", "UltraLight Italic",
}

local T = text_data.new()
local valid = nil

local function base()
    text_data.set(T, { text = "", color = WHITE, font = 9, font_size = 13, just_ver = 1, just_hor = 0,
        bk_color = 0x00000000, border_width_top = 0, border_width_bottom = 0,
        border_width_left = 0, border_width_right = 0 })
end

local function scan()
    if valid then return end
    valid = {}
    if not asset_get_valid then return end
    for id = 0, 31 do
        local ok, answer = pcall(asset_get_valid, 15, id)
        if ok and answer == true then valid[#valid + 1] = id end
    end
end

function init(args) base() end
function set_mode(args) end
function set_value(args) end

function draw(args)
    scan()
    draw_rect(0, 0, 480, 272, BLACK)
    draw_rect(0, 0, 480, 3, ORANGE)

    local ids = {}
    for _, id in ipairs(valid) do ids[#ids + 1] = tostring(id) end
    text_data.set(T, { text = "Fonts (type 15) valid: " .. (#ids > 0 and table.concat(ids, ", ") or "none"),
        color = ORANGE, font = 9, font_size = 13 })
    draw_text(T, 10, 6, 460, 18)

    -- Two columns of eight, each line written in the face it names.
    for index = 0, 15 do
        local column = index < 8 and 0 or 1
        local row = index % 8
        local x = 10 + column * 236
        local y = 30 + row * 30
        text_data.set(T, { text = tostring(index) .. " " .. FACES[index] .. "  Ag 128",
            color = WHITE, font = index, font_size = 16 })
        draw_text(T, x, y, 230, 26)
    end
end
