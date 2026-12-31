/**
 * Default property trees for each section type.
 * These are the building blocks — every component is assembled from these.
 *
 * Structure matches the document tree's format:
 *   _type: node type identifier
 *   _children: child nodes (keyed by type name)
 *   all other keys: properties
 */

export const SECTION_DEFAULTS = {

  /** Core — mandatory. The component's identity. */
  Core: {
    _type: 'Core',
    // id is generated at creation time by createControl()
    name: '',
    controlType: '',
    tooltip: '',
    screenReaderText: '',
    stylePreset: '',
    controlSetId: '',
    controlForm: '',
    formSize: 100,
    formDepth: 60,
    formDivisions: 12,
    formShowValue: true,
    formFaceColour: 'FFDEDBD2',
    formHousingColour: 'FF171A20',
    formInkColour: 'FF20282C',
    formLabelColour: 'FF20282C',
    formAccentColour: 'FF40BCCC',
    visible: true,
    enabled: true,
    locked: false,
    zIndex: 0,
    alwaysOnTop: false,
    layer: 'Main',
    // The control's own menu (utils/menuModel.js): rows authored in the Core tab, opened by a
    // right-click or, for a menu button, by a click, a press or the pointer resting on it. 'off' is every control before menus existed.
    menu: { opens: 'off', title: '', width: 0, density: 'normal', accent: '', reset: false, rows: [] },
  },

  /** Transform — always present. Position, size, spatial properties. */
  Transform: {
    _type: 'Transform',
    x: 0,
    y: 0,
    // Which corner/edge of the PARENT's content box this control is measured from. 'topLeft' is
    // absolute x/y — today's behaviour and the default, so nothing existing moves. Any other value
    // makes x/y an INSET from that corner, which is what lets a section title stay at the top-right
    // of a box whose width is derived from its contents rather than authored.
    anchor: 'topLeft',
    // Whether this control holds its parent open. Decoration — a title, a badge, a logo — should
    // not: a title near the right edge would otherwise make the section as wide as wherever the
    // title sits, so moving the title would resize the section. Exactly backwards.
    affectsFit: true,
    width: 100,
    height: 40,
    minWidth: 0,
    minHeight: 0,
    maxWidth: 0,    // 0 = no limit
    maxHeight: 0,   // 0 = no limit
    aspectLock: false,
    opacity: 1.0,
    rotation: 0,
    scale: 1,
  },

  /** Background — the complete visual shell: fill + border + corners. */
  Background: {
    _type: 'Background',
    _children: {
      Fill: {
        _type: 'Fill',
        layerOrder: ['solid', 'gradient', 'image', 'overlay'],
        colour: '{surface}',
        solidEnabled: true,
        solidBlend: 'normal',
        solidClipMode: 'shape',
        solidMuted: false,
        gradientEnabled: false,
        gradientOpacity: 100,
        gradientName: '',
        gradientBlend: 'normal',
        gradientClipMode: 'shape',
        gradientMuted: false,
        gradient: null,
        imageEnabled: false,
        imageMuted: false,
        imageSrc: '',
        imageOpacity: 100,
        imageFit: 'fill',
        imageAlign: 'center',
        imageOffsetX: 0,
        imageOffsetY: 0,
        imageBlend: 'normal',
        imageBlur: 0,
        imageTint: 'FFFFFF',
        imageFlipH: false,
        imageFlipV: false,
        imageRotation: 0,
        imageGrayscale: false,
        imageSaturation: 100,
        imageBrightness: 100,
        imageContrast: 100,
        imageTileScale: 1.0,
        imageClipMode: 'shape',
        overlayEnabled: false,
        overlayMuted: false,
        overlaySrc: '',
        overlayOpacity: 100,
        overlayFit: 'tile',
        overlayAlign: 'center',
        overlayOffsetX: 0,
        overlayOffsetY: 0,
        overlayBlend: 'normal',
        overlayBlur: 0,
        overlayTint: 'FFFFFF',
        overlayFlipH: false,
        overlayFlipV: false,
        overlayRotation: 0,
        overlayGrayscale: false,
        overlaySaturation: 100,
        overlayBrightness: 100,
        overlayContrast: 100,
        overlayTileScale: 1.0,
        overlayClipMode: 'shape',
        soloLayer: '',
      },
      Border: {
        _type: 'Border',
        enabled: true,
        linked: true,           // all sides same vs independent
        // --- uniform (when linked: true) ---
        style: 'solid',         // solid / dashed / dotted / double / groove / ridge / inset / outset / none
        thickness: 2,
        dotRadius: 2,           // dot size (radius) when style is 'dotted'; thickness becomes gap between dots
        colour: 'FFFFFFFF',
        // --- fill modes (per-side, multi-selectable) ---
        fillSolid: true,        // solid colour fill active
        fillGradient: false,    // gradient fill active
        fillImage: false,       // image fill active
        fillOverlay: false,     // overlay fill active
        imageSrc: '',           // data URL for image fill
        overlaySrc: '',         // data URL for overlay fill
        gradient: null,         // gradient data { type, angle, stops, ... }
        gradientFlow: 'across', // across / follow
        // --- double line (when style is 'double') ---
        doubleGap: 2,                 // gap between the two lines
        // --- per-side (when linked: false) ---
        top:    { style: 'solid', thickness: 2, dotRadius: 2, doubleGap: 2, colour: 'FFFFFFFF', fillSolid: true, fillGradient: false, fillImage: false, fillOverlay: false, imageSrc: '', overlaySrc: '', gradient: null, gradientFlow: 'across' },
        right:  { style: 'solid', thickness: 2, dotRadius: 2, doubleGap: 2, colour: 'FFFFFFFF', fillSolid: true, fillGradient: false, fillImage: false, fillOverlay: false, imageSrc: '', overlaySrc: '', gradient: null, gradientFlow: 'across' },
        bottom: { style: 'solid', thickness: 2, dotRadius: 2, doubleGap: 2, colour: 'FFFFFFFF', fillSolid: true, fillGradient: false, fillImage: false, fillOverlay: false, imageSrc: '', overlaySrc: '', gradient: null, gradientFlow: 'across' },
        left:   { style: 'solid', thickness: 2, dotRadius: 2, doubleGap: 2, colour: 'FFFFFFFF', fillSolid: true, fillGradient: false, fillImage: false, fillOverlay: false, imageSrc: '', overlaySrc: '', gradient: null, gradientFlow: 'across' },
      },
      Corners: {
        _type: 'Corners',
        linked: true,           // all corners same vs independent
        // --- uniform (when linked: true) ---
        borderEnabled: true,    // border draws around corners
        radius: 0,
        style: 'rounded',      // rounded / chamfer / notch / straight
        direction: 'outward',   // outward / inward
        borderStyle: 'solid',   // solid / dashed / dotted / double / groove / ridge / inset / outset  (line style, same as sides)
        thickness: 2,           // border thickness at corners (gap between dots when dotted)
        dotRadius: 2,           // dot size (radius) when borderStyle is 'dotted'
        doubleGap: 2,           // gap between the two lines (when borderStyle is 'double')
        doubleAnchor: 'center', // center / outer / inner
        doubleDirection: 'outward', // inward / outward
        colour: 'FFFFFFFF',     // border colour at corners
        // --- fill modes (per-corner, multi-selectable) ---
        fillSolid: true,
        fillGradient: false,
        fillImage: false,
        fillOverlay: false,
        imageSrc: '',
        overlaySrc: '',
        gradient: null,
        gradientFlow: 'across',       // across / follow
        cornerGradientMode: 'radial',  // 'radial' | 'tangential' | 'inherit'
        cornerGradientFlip: false,     // reverse direction for radial / tangential
        cornerGradientInheritSide: 'A', // 'A' or 'B' — for top-left: A=top, B=left
        // --- per-corner (when linked: false) ---
        topLeft:     { radius: 0, borderEnabled: true, style: 'rounded', direction: 'outward', borderStyle: 'solid', thickness: 2, dotRadius: 2, doubleGap: 2, doubleAnchor: 'center', doubleDirection: 'outward', colour: 'FFFFFFFF', fillSolid: true, fillGradient: false, fillImage: false, fillOverlay: false, imageSrc: '', overlaySrc: '', gradient: null, gradientFlow: 'across', cornerGradientMode: 'radial', cornerGradientFlip: false, cornerGradientInheritSide: 'A' },
        topRight:    { radius: 0, borderEnabled: true, style: 'rounded', direction: 'outward', borderStyle: 'solid', thickness: 2, dotRadius: 2, doubleGap: 2, doubleAnchor: 'center', doubleDirection: 'outward', colour: 'FFFFFFFF', fillSolid: true, fillGradient: false, fillImage: false, fillOverlay: false, imageSrc: '', overlaySrc: '', gradient: null, gradientFlow: 'across', cornerGradientMode: 'radial', cornerGradientFlip: false, cornerGradientInheritSide: 'A' },
        bottomLeft:  { radius: 0, borderEnabled: true, style: 'rounded', direction: 'outward', borderStyle: 'solid', thickness: 2, dotRadius: 2, doubleGap: 2, doubleAnchor: 'center', doubleDirection: 'outward', colour: 'FFFFFFFF', fillSolid: true, fillGradient: false, fillImage: false, fillOverlay: false, imageSrc: '', overlaySrc: '', gradient: null, gradientFlow: 'across', cornerGradientMode: 'radial', cornerGradientFlip: false, cornerGradientInheritSide: 'A' },
        bottomRight: { radius: 0, borderEnabled: true, style: 'rounded', direction: 'outward', borderStyle: 'solid', thickness: 2, dotRadius: 2, doubleGap: 2, doubleAnchor: 'center', doubleDirection: 'outward', colour: 'FFFFFFFF', fillSolid: true, fillGradient: false, fillImage: false, fillOverlay: false, imageSrc: '', overlaySrc: '', gradient: null, gradientFlow: 'across', cornerGradientMode: 'radial', cornerGradientFlip: false, cornerGradientInheritSide: 'A' },
        // sideA/sideB mapping:
        //   TL: sideA = top edge,    sideB = left edge
        //   TR: sideA = top edge,    sideB = right edge
        //   BL: sideA = bottom edge, sideB = left edge
        //   BR: sideA = bottom edge, sideB = right edge
      },
    },
  },

  /** Text — text content + styling. */
  Text: {
    _type: 'Text',
    content: '',
    editable: false,               // may an LCD edit zone rewrite this text? (Labels)
    _children: {
      Fill: {
        _type: 'Fill',
        mode: 'solid',
        colour: '{text.primary}',
        order: 50,
        gradientEnabled: false,
        gradientName: '',
        gradient: null,
        imageEnabled: false,
        imageSrc: '',
        imageOpacity: 100,
        imageFit: 'cover',
        imageAlign: 'center',
        imageOffsetX: 0,
        imageOffsetY: 0,
        imageTint: 'FFFFFFFF',
        imageRotation: 0,
        imageTileScale: 1,
        textureEnabled: false,
        textureSrc: '',
        textureOpacity: 100,
        textureTint: 'FFFFFFFF',
        textureOffsetX: 0,
        textureOffsetY: 0,
        textureRotation: 0,
        textureTileScale: 1,
      },
      Font: {
        _type: 'Font',
        family: 'Arial',
        weight: 'Regular',
        weightValue: 400,
        style: 'Normal',
        size: 12,
        caseMode: 'normal',
        scriptMode: 'normal',
        baselineShift: 0,
        ligatures: true,
        stylisticAlternates: false,
        oldstyleFigures: false,
        tabularFigures: false,
        fractions: false,
        slashedZero: false,
        variationAxes: {},
        underline: false,
        strikethrough: false,
        overline: false,
        wordSpacing: 0,
        letterSpacing: 0,
        underlineOffset: 0,
        underlineThickness: 1,
        underlineColour: '',
        underlineInsetLeft: 0,
        underlineInsetRight: 0,
        underlineGap: 0,
        underlineLayer: 'back',
        strikethroughOffset: 0,
        strikethroughThickness: 1,
        strikethroughColour: '',
        strikethroughInsetLeft: 0,
        strikethroughInsetRight: 0,
        strikethroughGap: 0,
        strikethroughLayer: 'back',
        overlineOffset: 0,
        overlineThickness: 1,
        overlineColour: '',
        overlineInsetLeft: 0,
        overlineInsetRight: 0,
        overlineGap: 0,
        overlineLayer: 'back',
      },
      Multiline: {
        _type: 'Multiline',
        wrapMode: 'word',
        paragraphMode: 'normal',
        paragraphWidth: 100,
        fillWidthMode: 'none',
        justifyLastLine: false,
        lastLineAlign: 'inherit',
        overflowMode: 'clip',
        maxLines: 0,
        fitMode: 'none',
        lineHeight: 1.2,
      },
      Effects: {
        _type: 'TextEffects',
        outlineEnabled: false,
        outlineWidth: 1,
        outlineThickness: 1,
        outlineDistance: 0,
        outlineFill: true,
        outlineColour: 'FF000000',
        outlineJoin: 'round',
        outlinePlacement: 'outer',
        outlineDashEnabled: false,
        outlineDashLength: 8,
        outlineDashGap: 4,
        outlineOrder: 40,
        stroke2Enabled: false,
        stroke2Placement: 'inner',
        stroke2Thickness: 1,
        stroke2Colour: 'FFFFFFFF',
        stroke2DashEnabled: false,
        stroke2DashLength: 6,
        stroke2DashGap: 3,
        stroke2Order: 45,
        knockout: false,
        shadowEnabled: false,
        shadowStyle: 'soft',
        shadowOffsetX: 1,
        shadowOffsetY: 1,
        shadowBlur: 2,
        shadowDistance: 12,
        shadowSteps: 8,
        shadowColour: '80000000',
        shadowOrder: 10,
        glowEnabled: false,
        glowSize: 4,
        glowIntensity: 1,
        glowColour: '80FFFFFF',
        glowOrder: 20,
        innerGlowEnabled: false,
        innerGlowSize: 3,
        innerGlowColour: '80FFFFFF',
        innerGlowOrder: 80,
        innerShadowEnabled: false,
        innerShadowOffsetX: 1,
        innerShadowOffsetY: 1,
        innerShadowBlur: 2,
        innerShadowColour: '80000000',
        innerShadowOrder: 60,
        blurEnabled: false,
        blurAmount: 1,
        motionEnabled: false,
        motionAngle: 0,
        motionDistance: 8,
        motionSteps: 4,
        motionColour: '80FFFFFF',
        motionOrder: 30,
        bevelEnabled: false,
        bevelStyle: 'emboss',
        bevelDepth: 1.5,
        bevelHighlightColour: '99FFFFFF',
        bevelShadowColour: '99000000',
        bevelOrder: 60,
        reflectionEnabled: false,
        reflectionAngle: 90,
        reflectionDistance: 8,
        reflectionIntensity: 0.45,
        reflectionBlur: 2,
        reflectionFadeMode: 'none',
        reflectionFadeAmount: 0,
        reflectionColour: 'FFFFFFFF',
        reflectionOrder: 5,
        copyEnabled: false,
        copyOffsetX: 2,
        copyOffsetY: 2,
        copyBlur: 0,
        copyColour: 'FF000000',
      },
      Position: {
        _type: 'Position',
        justification: 'centred',
        readingOrientation: 'ltr',
        flowMode: 'rotate',
        flowAngle: 0,
        flowStepX: 8,
        flowStepY: 8,
        flowRadius: 48,
        flowSweep: 180,
        flowDistribution: 'natural',
        flowFacing: 'path',
        flowSide: 'center',
        flowReverse: false,
        flowStartOffset: 0,
        flowFixedAdvance: 0,
        flowAmplitude: 18,
        flowFrequency: 1,
        flowTurns: 2,
        flowPerimeterInset: 0,
        flowStairUnit: 'character',
        flowPathStartX: 0,
        flowPathStartY: 50,
        flowPathC1X: 33,
        flowPathC1Y: 0,
        flowPathC2X: 66,
        flowPathC2Y: 100,
        flowPathEndX: 100,
        flowPathEndY: 50,
        flowPolylinePoints: [
          { x: 0, y: 50 },
          { x: 33, y: 20 },
          { x: 66, y: 80 },
          { x: 100, y: 50 },
        ],
        flowFreehandPoints: [
          { x: 0, y: 50 },
          { x: 20, y: 25 },
          { x: 45, y: 75 },
          { x: 70, y: 15 },
          { x: 100, y: 50 },
        ],
        orientation: 'horizontal',
        paddingLeft: 4,
        paddingRight: 4,
        paddingTop: 0,
        paddingBottom: 0,
        offsetX: 0,
        offsetY: 0,
      },
    },
  },

  // Border is now part of Background._children.Border (not a standalone section).

  /** Grid — visual grid, cell data, snap. Foundation for arpeggiators, drum pads, etc. */
  Grid: {
    _type: 'Grid',
    enabled: true,
    visible: true,
    columns: 0,
    rows: 0,
    cellWidth: 0,
    cellHeight: 0,
    snap: false,
    size: 10,
    colour: '33FFFFFF',
    lineWidth: 1,
    style: 'lines',
    _children: {
      Cells: { _type: 'Cells' },
      Points: { _type: 'Points' },
    },
  },

  /** Mouse — interaction behavior (cursor, clicks, focus, drag). */
  Mouse: {
    _type: 'Mouse',
    cursor: 'default',
    interceptClicks: true,
    interceptChildClicks: false,
    bringToFrontOnClick: false,
    draggable: false,
    hitTestShape: 'rectangle',
    focusable: false,
    focusOutline: false,
    tabIndex: -1,
    // Drag feel, layered over whatever the control's own geometry resolves to.
    // 'auto' + sensitivity 1 + no inversion is the behavior every panel had
    // before these existed, so an untouched control is unaffected.
    dragMode: 'auto',
    dragSensitivity: 1,
    invertX: false,
    invertY: false,
  },

  /** Icon — icon/image display. */
  Icon: {
    _type: 'Icon',
    source: 'library',
    assetId: '',
    name: '',
    size: 16,
    fit: 'contain',
    tint: 'FFFFFFFF',
    opacity: 1,
    rotation: 0,
    flipH: false,
    flipV: false,
    _children: {
      Fill: { _type: 'Fill', mode: 'solid', colour: 'FFFFFFFF' },
      Effects: {
        _type: 'IconEffects',
        shadowEnabled: false,
        shadowOffsetX: 0,
        shadowOffsetY: 2,
        shadowBlur: 4,
        shadowColour: '66000000',
        glowEnabled: false,
        glowSize: 4,
        glowColour: '66FFFFFF',
        blurEnabled: false,
        blurAmount: 0,
      },
    },
  },

  /** Content Layout — shared text/icon arrangement. */
  ContentLayout: {
    _type: 'ContentLayout',
    mode: 'text_only',
    horizontalAlign: 'center',
    verticalAlign: 'center',
    gap: 8,
    paddingLeft: 8,
    paddingRight: 8,
    paddingTop: 6,
    paddingBottom: 6,
    textOffsetX: 0,
    textOffsetY: 0,
    iconOffsetX: 0,
    iconOffsetY: 0,
    textAboveIcon: true,
    textZIndex: 2,
    iconZIndex: 1,
    // A lamp beside the legend, lit while the control is checked: an LED, a jewel lens, or a
    // small lit window. What a toggle IS on an amp or a desk, as opposed to a button that changes
    // colour. 'none' draws nothing and every existing control is on 'none'. The text and icon
    // move over by the lamp's width plus the gap so the legend never sits on it.
    lamp: 'none',            // none / led / jewel / window
    lampSide: 'left',        // left / right
    lampSize: 9,
    lampGap: 8,
    lampColour: '{accent}',
    lampOffColour: '{control.track}',
    lampBezelColour: '{border.surface}',
  },

  /** Effects — shadows, bevel/emboss, CSS filters, blend mode. */
  Effects: {
    _type: 'Effects',
    _children: {
      Shadows: {
        _type: 'Shadows',
        items: [
          { enabled: false, type: 'drop', offsetX: 0, offsetY: 2, blur: 4, spread: 0, colour: '66000000' },
        ],
      },
      Bevel: {
        _type: 'Bevel',
        enabled: false,
        style: 'outer-bevel',    // outer-bevel / inner-bevel / emboss / pillow-emboss
        depth: 100,
        size: 5,
        softness: 0,
        angle: 135,
        highlightColour: 'FFFFFF',
        highlightOpacity: 75,
        shadowColour: '000000',
        shadowOpacity: 75,
      },
      Filters: {
        _type: 'Filters',
        blur: 0,
        brightness: 100,
        contrast: 100,
        saturation: 100,
        hueRotate: 0,
        grayscale: 0,
        sepia: 0,
        invert: 0,
      },
      Blend: {
        _type: 'Blend',
        mode: 'normal',
      },
      // A lit material: bump-mapped noise shaded by one distant lamp, multiplied onto whatever
      // the surface already paints (utils/materialFilter.js). Bead-blast, brushed metal, leather,
      // hammertone — the finishes that make a control read as a thing rather than a colour. The
      // lamp normally comes from the panel's control set so every surface is lit from the same
      // side; `lampFollowsSet: false` pins this surface's own azimuth and elevation.
      Material: {
        _type: 'Material',
        enabled: false,
        kind: 'blast',           // blast / brushed / leather / hammer / rubber / glass
        strength: 100,           // relief depth, % of the kind's recipe
        shine: 100,              // specular, % of the kind's recipe
        grain: 100,              // noise frequency, % of the kind's recipe
        lampFollowsSet: true,
        lampAzimuth: 225,
        lampElevation: 48,
      },
    },
  },

  /** Children — contains nested Controls (keyed by Core.id in _children). */
  Children: {
    _type: 'Children',
    layout: 'none',
    gap: 0,
    padding: 0,
    clip: false,
    // Size derived from contents, per axis — see utils/containerFit.js. Both LOCKED is the default
    // and is exactly today's behaviour, so no panel that already exists changes when this ships.
    // Per axis rather than one enum because a row of sections wants equal heights and variable
    // widths, which a single mode cannot say.
    fitWidth: 'locked',
    fitHeight: 'locked',
    // Floors for a fitted axis. A section holding one small knob should not collapse to 40x40 and
    // break a row of otherwise equal sections; 0 means "no floor", which is pure fit.
    minWidth: 0,
    minHeight: 0,
    // Per-side padding, falling back to `padding` when unset. A section header needs more room at
    // the top than at the sides, and one number cannot express that.
    paddingLeft: null,
    paddingRight: null,
    paddingTop: null,
    paddingBottom: null,
    _children: {},
  },

  /**
   * Display — the LCD/segment screen surface. Panel technology, character grid,
   * lit/unlit palette, backlight, contrast and glass realism. The text shown on
   * the screen lives here (lines) so the LCD renders self-contained.
   */
  Display: {
    _type: 'Display',
    panelType: 'character',        // character | segment | graphic
    segmentType: '16',             // 7 | 9 | curved9 | 14 | 16
    pixelWidth: 0,                 // graphic mode pixel columns (0 = auto from cols)
    pixelHeight: 0,                // graphic mode pixel rows (0 = auto from rows)
    imageSrc: '',                  // graphic mode: image to dither onto the grid
    imageDither: true,             // Floyd–Steinberg dither vs hard threshold
    // Graphic-mode animation layer (plays behind the zones/text):
    animMode: 'off',               // off | file (GIF/APNG/sprite sheet) | preset
    animSrc: '',                   // uploaded animation file (data URL)
    animFrames: 0,                 // sprite-sheet frame count (0 = animated file)
    animFps: 12,                   // sprite-sheet playback rate
    animLoop: true,                // loop, or hold the last frame
    animPreset: 'wave',            // wave | scanner | rain | starfield | spinner | plasma
    animSpeed: 1,                  // preset speed multiplier
    palette: 'greenStn',           // preset palette id (see LcdDisplayRenderer)
    rows: 2,
    cols: 16,
    lines: ['PATCH:INIT VOICE', 'VOL120  PAN C   '],
    // The glass follows the control set (models/controlSets.js `display.*`): the base set gives
    // back exactly the green STN these used to be as literals, so no saved display changes.
    litColour: '{display.lit}',         // lit phosphor (foreground)
    unlitColour: '{display.unlit}',     // faint unlit "ghost" segment
    screenColour: '{display.screen}',   // screen substrate behind the pixels
    backlightOn: true,
    backlightColour: '{display.backlight}',   // backlight wash
    brightness: 100,               // 0..100 (foreground intensity)
    contrast: 55,                  // 0..100 (LCD trim-pot feel)
    brightnessSourceId: '',        // range control that drives brightness live in preview
    backlightSourceId: '',         // switch/button control that drives the backlight on/off
    glassTint: '14FFFFFF',         // glass sheen overlay
    showGlass: true,               // draw the diagonal glass sheen overlay
    showGhost: true,               // faint unlit cells behind the text
    showScanlines: false,          // horizontal scanline overlay
    showGrid: false,               // faint pixel/cell grid lines
    // CGRAM — eight user-definable 5x8 glyphs, exactly as a real HD44780 has. ALWAYS EIGHT SLOTS,
    // initially blank, because that is what the hardware is: an empty slot draws nothing and is not
    // a glyph. (It also means an index-addressed script verb always has a slot to write to, which
    // Pixel.elements — an array that starts empty — does not. See
    // docs/design/display-component-futures.md, proposal 2.)
    //   bits  eight rows of 5, '#'/'.' separated by '|'; '1'/'0' and no separators also parse
    //   for   an ordinary character this glyph stands in for wherever it appears, e.g. '█', which
    //         is how `bar` becomes a segmented bargraph with a baseline without the zone engine
    //         knowing glyphs exist. A claim on \x00..\x07 is refused: it would displace a slot.
    // Addressed in zone text as \x00..\x07, the way the hardware addresses CGRAM.
    glyphs: [
      { bits: '', for: '' }, { bits: '', for: '' }, { bits: '', for: '' }, { bits: '', for: '' },
      { bits: '', for: '' }, { bits: '', for: '' }, { bits: '', for: '' }, { bits: '', for: '' },
    ],
    dotMatrix: false,              // render glyphs as a dot grid (dot-matrix look)
    dotShape: 'round',             // round | square
    dotPitch: 0,                   // dot cell size px (0 = auto from cell size)
    charSpacing: 1,                // extra px between characters
    lineSpacing: 3,                // extra px between rows
    padding: 10,                   // inset from the bezel to the screen
    fontScale: 1,                  // relative glyph size
    // Motion (driven by a rAF ticker in the renderer)
    scroll: 'off',                 // off | left | right (marquee for long lines)
    scrollSpeed: 4,                // characters per second
    scrollMode: 'loop',            // loop | bounce (ping-pong)
    scrollGap: 3,                  // blank chars between loop repeats
    scrollRepeat: 0,               // 0 = infinite; N = scroll N times then settle
    blink: false,                  // blink the lit text on/off
    blinkRate: 500,                // ms per blink half-cycle
    cursor: 'off',                 // off | block | underline
    cursorRow: 0,
    cursorCol: 0,
    cursorBlink: true,
    // Screen effects (utils/lcdEffects.js; the Components showcase's LCD, phase 2): what plays in the
    // screen itself, a cell at a time, in Preview and an exported plug-in. All off: as it always was.
    powerOn: 'off',                // off | fade | selftest | warmup | splash: as the panel opens
    splashText: '',                // a boot splash's words, '|' between rows ('' = READY)
    changeEffect: 'off',           // off | roll | flash | type | ghost | decode: as its words change
    pageEffect: 'off',             // off | wipe | slide | blank | dissolve: as its page changes
    idleDim: 0,                    // seconds with nothing new before the backlight dims (0 = never)
    idleLevel: 30,                 // how bright it dims to, percent
    messageFlash: false,           // the backlight flashes twice as an overlay page comes up
    // Value-driven display: lines can contain {value}, {pct}, {bar} / {bar:N}
    // tokens that expand from this value. It's the binding target for device
    // parameters / routed component values.
    value: 64,
    valueMin: 0,
    valueMax: 127,
    valuePrecision: 0,
    valuePrefix: '',
    valueSuffix: '',
    valueSourceId: '',             // Core.id of a panel control whose value drives
                                   // this display in preview ('' = use static value)
    // Extra value fields for multi-source displays. Field 1 is the primary
    // value above; fields[] are addressed as {v2}/{p2}/{b2}, {v3}/... in lines.
    // Each: { sourceId, value, min, max, precision, prefix, suffix }.
    fields: [],
    // Zones / layouts / pages. When layouts is non-empty the display composes its
    // rows from the active layout's zones instead of the lines/tokens above.
    // layout: { id, name, timeoutMs, timeoutTo, lines, zones:[ { id,name,row,colStart,colEnd,show,
    //   sourceId,text,label,precision,prefix,suffix,radix,align,priority,visible,press } ] }.
    //
    // `lines` is the layout's own text, one string per row, as `lines` above is the display's: what
    // a script writes there with text() and clear(), and what the inspector's Text rows edit while
    // the layout is the one being edited. It is drawn first and the zones paint over it, so it
    // shows wherever no zone paints. Absent, the layout has no text of its own.
    //
    // `timeoutMs`/`timeoutTo` are a layout's AUTO-RETURN, and the one page transition a value
    // cannot express: selectorMap and overlays are pure functions of the current values, and
    // "five seconds after you last touched it" is not a value. Declared on the page rather than on
    // the key that opened it, because "this page does not stay" is true however you arrived.
    // An empty `timeoutTo` means stop overriding — back to the selector or the default.
    // Only a layout reached by a PRESS runs the timer; timing out of a selector-chosen layout
    // would fight the selector, which would choose it again on the next frame.
    //
    // `press` makes a zone a SOFT KEY — the region it already occupies becomes a hit target, the
    // way F1..F6 sit under a hardware screen. One of:
    //   { layout: 'id' }        navigate to another layout
    //   { set: 'name', to: n }  write a value to another control, addressed by name
    //   { cursor: 1 | -1 }      move the selection on this display, wrapping at both ends
    //
    // `visibleWhen: { cursor: N }` shows a zone only at one selection index — which is how a menu
    // draws its marker: one arrow zone per row. A zone hidden this way is not pressable either.
    // `cursorMax` on the LAYOUT is how many items that page has (0 = no list, the default), because
    // a two-item menu and a six-item one are different pages.
    // A zone without one is inert, and the display stays display-only otherwise: only a zone that
    // DECLARES an action takes a press. See docs/design/display-component-futures.md, proposal 4.
    layouts: [],
    // pages: which layout is active. selector maps a control's value to a layout;
    // overlays transiently show a layout on a trigger for a duration / until change.
    pages: {
      defaultLayoutId: '',
      selectorSourceId: '',
      selectorMap: [],             // [{ when, layoutId }]
      overlays: [],                // [{ id, layoutId, sourceId, duration, dismiss }]
    },
    // Which controls count as "@active" (Core.ids). Empty = any control.
    activeScope: [],
    // A zone's sourceId is normally a control's Core.id. Three reserved forms are not:
    //   '@active' / '@active#kind'   whichever control was last touched
    //   '@edit'                      this display's own editText buffer
    //   '@state:<key>'               this display's own state; today the only key is 'cursor'
    //   '@param:<id>'                a DEVICE PARAMETER, with no control in between — optionally
    //                                '@param:<role>:<id>' for a panel driving more than one device.
    //                                Its value comes from stores/deviceParameterValues.js, and its
    //                                name and range from the role's profile.
    // Editable text field (e.g. a preset name). A zone with show:'edit' bound to
    // the reserved "@edit" source displays this buffer; in preview the screen is
    // focusable and edits it live (keyboard type/caret, or a knob/wheel cycling
    // the character under the caret). It's a named, bindable text value so it can
    // later drive a device patch-name parameter.
    editText: 'INIT',              // the current string
    editCharset: 'upper',          // upper | alnum | ascii | digits
    editMaxLength: 16,             // 0 = unbounded
  },

  /**
   * Pixel — a free-pixel dot-matrix surface (OLED/GLCD style). Everything is
   * addressed in grid pixels: elements are placed at (x, y, w, h) on a
   * pixelsW × pixelsH grid — no character rows/columns.
   */
  Pixel: {
    _type: 'Pixel',
    pixelsW: 128,                  // grid resolution (pixels)
    pixelsH: 64,
    palette: 'oledWhite',
    litColour: 'FFF2F2F2',
    unlitColour: '14FFFFFF',
    screenColour: 'FF000000',
    backlightOn: true,
    backlightColour: '4D0E5A2E',   // subtle green wash (was fully transparent: an "on" backlight that painted nothing)
    brightness: 100,
    contrast: 55,
    brightnessSourceId: '',        // range control that drives brightness live in preview
    backlightSourceId: '',         // switch control that drives the backlight on/off
    glassTint: '14FFFFFF',
    showGlass: true,
    showGhost: true,               // faint unlit dots
    showScanlines: false,
    dotShape: 'round',             // round | square
    gamma: 1,                      // brightness response curve (>1 lifts mids)
    glow: 0,                       // 0..1 bloom halo under lit dots
    showGrid: false,               // design-time grid overlay (editor aid, not painted at runtime)
    snapGrid: 0,                   // snap element drags to this pixel step (0 = free)
    padding: 8,                    // bezel inset (screen px, not grid px)
    imageSrc: '',                  // static image dithered onto the grid
    imageDither: true,
    imageColour: false,            // keep the image's colours (posterized) vs 1-bit
    animColour: false,             // global anim: colour frames / hue-cycling presets
    // Animation layer (plays behind the elements) — same engine as the LCD.
    animMode: 'off',
    animSrc: '',
    animFrames: 0,
    animSpriteCols: 0,             // sprite columns (0 = single horizontal strip)
    animFps: 12,
    animLoop: true,
    animPreset: 'wave',
    animSpeed: 1,
    // Which controls count as "@active" (Core.ids). Empty = any control.
    activeScope: [],
    // On-screen editable text (an 'edit' element bound to '@edit' shows/edits
    // this buffer; the same edit engine as the LCD).
    editText: 'INIT',              // the current string
    editCharset: 'upper',          // upper | alnum | ascii | digits
    editMaxLength: 16,             // 0 = unbounded
    // Optional custom bitmap font from a glyph sprite sheet. Elements set
    // font:'custom' to use it. { src(dataURL), glyphW, glyphH, cols, first(charCode) }.
    customFont: null,
    // A second sheet, the same shape, for the power-on splash alone: larger letters than the text's
    // own, without doubling dots. Empty: the splash is in customFont, else the built-in face.
    splashFont: null,
    // The scene: pixel-addressed elements. Each:
    // { id, name, kind (static|name|value|pct|midiValue|note|text|state|
    //   hbar|vbar|hslider|vslider|needle), x, y, w, h, sourceId, align,
    //   precision, prefix, suffix, label, radix, frame, ticks, peakHold,
    //   smooth, visible }
    // Text kinds draw at (x, y) with font height h (w > 0 clips/aligns);
    // widget kinds fill the (x, y, w, h) rect.
    //
    // `name` is the SCRIPT HANDLE and nothing else — never drawn, unlike
    // `label`. A script addresses an element by it (ce.components.pixel.text,
    // .show, .x …), because the two keys that already existed cannot be used:
    // the index is the paint order, which the inspector's arrows rewrite, and
    // `id` is an `el_…` the UI never shows. The same name on two layouts is
    // one element on two pages — duplicating a layout keeps names and mints
    // new ids — and a verb writes every element carrying it.
    // See utils/pixelElements.js and design/display-component-futures.md #2.
    elements: [],
    // Layouts/pages (same engine as the LCD): when layouts is non-empty the
    // active layout's elements replace the flat list above.
    // layout: { id, name, elements: [...] }
    layouts: [],
    layoutTransition: 'none',      // none | fade | slide — animate on layout switch
    transitionMs: 250,
    // Screen effects (utils/pixelEffects.js), played on the dots in Preview and the plug-in, never
    // on the editor's canvas. Off, every one: a display draws exactly as before.
    powerOn: 'off',                // as the panel opens: off | fade | selftest | warmup | crt | splash
    splashText: '',                // the boot splash's words, '|' between lines (empty: READY)
    changeEffect: 'off',           // as an element's words change: off | roll | flash | type | ghost | decode | dissolve
    pageEffect: 'off',             // as its page changes: off | wipe | blank | dissolve | pixelate | cascade
    elementEntry: 'off',           // as a page shows, its elements arrive: off | slide | bounce
    idleDim: 0,                    // seconds with nothing new before the backlight dims (0 = never)
    idleLevel: 30,                 // how bright it dims to, percent
    messageFlash: false,           // the backlight flashes twice as an overlay comes up
    afterglowMs: 0,                // phosphor: a dot fades over this long as it goes out (0 = at once)
    refreshRoll: false,            // phosphor: a brighter band rolls down the glass
    burnIn: false,                 // phosphor: a dot lit a long while stays faintly when it goes out
    // Settings that reach every element at once; each element's own still works.
    scrollAll: false,              // every line too long for its box scrolls
    blinkAll: false,               // everything on it blinks
    smoothAll: false,              // every bar, slider and needle eases to its value
    peakAll: false,                // every bar holds its peak
    // A stand-in for a signal, in Preview only: elements with nothing behind them move ('' = none;
    // program | sweep | bursts, the Meter's).
    testSignal: '',
    pages: {
      defaultLayoutId: '',
      selectorSourceId: '',
      selectorMap: [],             // [{ when, layoutId }]
      overlays: [],                // [{ id, layoutId, sourceId, duration, dismiss }]
    },
  },

  /** Behavior — interaction family, role, and value model. */
  Behavior: {
    _type: 'Behavior',
    buttonType: 'momentary',
    subtype: 'action',
    family: 'trigger',
    role: 'button',
    valueType: 'none',
    defaultValue: null,
    fireOn: 'onRelease',
    activeWhileHeld: false,
    repeatEnabled: false,
    repeatDelay: 300,
    repeatInterval: 120,
    allowUncheck: true,
    allowDeselect: false,
    visualStyle: 'radio',
    wrapBehavior: true,
    holdDuration: 1200,
    requiredClicks: 2,
    clickWindow: 350,
    disableAfterUse: true,
    lockoutDuration: 0,
    selectionMode: 'none',
    enumValues: [],
    wrapEnum: false,
    groupId: '',
    allowMixed: false,
    uncheckOnClick: false,
    pressMode: 'pressRelease',
    toggleOn: 'release',
    orientation: 'horizontal',
    itemColumns: 0,
    geometry: 'linear',
    valueMode: 'single',
    direction: 'ltr',
    min: 0,
    max: 1,
    step: 1,
    defaultCurrentValue: 0,
    defaultStartValue: 0,
    defaultEndValue: 1,
    centerValue: 0.5,
    fillOrigin: 'min',
    circularDiameter: 0,
    startAngle: 135,
    sweepAngle: 270,
    allowWrapAround: false,
    allowHandleCross: false,
    activeHandlePolicy: 'currentFirst',
    trackClickMode: 'moveNearestHandle',
    keyboardEnabled: true,
    focusable: true,
    activationKeys: ['Enter', 'Space'],
    arrowKeyAdjust: false,
    pageKeyAdjust: false,
    homeEndAdjust: false,
    dragEnabled: false,
    wheelEnabled: false,
    reverseMouseDirection: false,
    // --- Value flow (the feedback/input direction) ---
    // `twoWay` is what every control has always been: the device's value moves it, and moving it
    // sends. `display` is the read-only half the output components need — a meter, an LCD bound
    // field, a pad-grid LED — and `input` is the opposite, a control that sends and is not moved by
    // feedback. See utils/displayMode.js; `readOnly: true` is accepted as the older spelling.
    valueFlow: 'twoWay',     // twoWay | display | input

    // --- Return-to-rest (spring-back) ---
    // One capability, many components: a pitch or mod wheel springing to centre, a ribbon returning
    // to rest, a joystick recentring, a spring fader. Each was about to reinvent it.
    //
    // `none` by default so nothing existing starts springing, and because most controls are
    // set-and-hold. See utils/returnToRest.js — and note that the glide EMITS: a spring-back that
    // moves the control and tells the device nothing leaves the synth bent.
    returnMode: 'none',      // none | center | min | max | rest
    returnValue: 0,          // the rest value when returnMode is 'rest'
    returnTime: 120,         // ms; 0 = snap, and exactly 0 emits no intermediate value
    returnCurve: 'exp',      // linear | exp | ease

    snapToStep: true,
    snapToTicks: false,
    emitValueCommit: false,
    emitActiveHandleChange: false,
    showTicks: true,
    majorTickCount: 11,
    minorTickCount: 3,
    majorTickLength: 12,
    minorTickLength: 7,
    tickPlacement: 'outside',
    // Which major stops draw: every one, only the two ends, or the ends and the centre — a scale
    // that marks min, max and the detent and nothing else. Minor ticks follow the majors shown.
    tickStops: 'all',             // all / ends / endsCentre
    // What a numeral tick prints: the stop's index (a dial's 0…10) or the value at the stop.
    tickNumerals: 'index',        // index / value
    // A knob's scale numbers (Parts.tickNumber): how many, evenly round the sweep, and what the
    // first and the last say — a synth panel's 0 2 4 6 8 10 is 6 from 0 to 10. 0 draws none.
    scaleNumberCount: 0,
    // A knob's scale on a radius of its own, a percentage of the track's (0: on the track): the
    // printed scale outside a value arc that runs close round the cap.
    tickRadius: 0,
    // A second scale further in, on a radius of its own (a percentage of the track's), with this many
    // divisions, long and short in turn: Dual Scale's ring of ticks on its collar. 0 draws none.
    secondScaleRadius: 0,
    secondScaleCount: 0,
    scaleNumberFrom: 0,
    scaleNumberTo: 10,
    // The labels riding the handles: the only text a knob or slider draws itself. Its name, value
    // and range ends are Labels of their own beside it (utils/labelShows.js).
    showHandleLabels: false,
    showCenterMarker: false,
    // Where the Labels tab puts a Label showing the value (utils/attachedLabels.js): 'below' the
    // knob or slider, or in the 'center' of its face, as a set whose knobs read there says.
    valueLabelPlacement: 'below',
    precision: 2,
    prefix: '',
    suffix: '',
    unit: '',
    rangeSeparator: ' - ',
    bandSeparator: ' | ',
    showSign: false,
    emitClick: true,
    emitValueChange: false,
    emitStateChange: true,
  },

  /** Value — user-facing display/internal/send mapping rows. */
  Value: {
    _type: 'Value',
    showMapping: false,
    rows: [],
    // Cascading selectors: id of the parent selector this list depends on
    // ('' = independent). When set, only rows whose `parentValue` matches the
    // parent's current selection (or is blank = shown for all) are visible.
    dependsOn: '',
    dependsResetOnChange: true, // reset this list's pick when the parent changes
    // Export a selector's choice by its stable name (internalValue) instead of
    // a bare row index — so the saved/automated value round-trips even when the
    // visible rows change (cascading lists). Default keeps the numeric index.
    storeByValue: false,
    segmentStyle: {
      shared: {},
      rows: {},
    },
  },

  /** Listbox — display + behaviour options for the always-open list component. */
  Listbox: {
    _type: 'Listbox',
    // --- Layout / appearance ---
    rowHeight: 0,                 // 0 = auto from font size; else fixed px
    density: 'comfortable',       // comfortable | compact (auto row height tweak)
    selectionStyle: 'bar',        // bar | stripe | outline | check | bold
    accentColour: '',             // selection colour (empty = Background border colour)
    zebra: false,                 // alternating row stripes
    cardRows: false,              // gaps + rounded corners per row
    showIcons: true,              // render per-row icons when present
    twoLine: false,               // show row subtitles on a second line
    showBadges: true,             // render per-row trailing badges
    showSwatch: false,            // render the per-row colour stripe/dot
    fadeEdges: false,             // top/bottom fade to hint scroll
    scrollbar: 'auto',            // auto | always | hidden | thin
    emptyText: 'No items',        // shown when there are no rows
    // --- Scroll / navigation ---
    scrollMode: 'line',           // line | smooth
    momentum: false,              // inertial flick scrolling (smooth mode)
    dragScroll: false,            // grab-and-swipe the list
    keyboardNav: true,            // arrows / page / home / end move selection
    scrollIntoView: true,         // keep the selected row visible
    // --- Search ---
    typeAhead: 'off',             // off | prefix | fuzzy — focus + type to jump
    filterBox: false,             // header search field that live-filters rows
    highlightMatch: true,         // highlight the matched substring
    // --- Interaction / animation ---
    hoverHighlight: true,         // highlight the row under the pointer
    hoverAnim: 'none',            // none | glow | slide | scale | icon
    selectionAnim: false,         // animate the selection indicator between rows
    confirmMode: 'single',        // single | double | enter — when a pick "commits"
    multiSelect: false,           // checkbox / ctrl-click multi-selection
    // --- Data (preset browser) ---
    choiceSource: 'rows',         // rows | devicePresets | factoryCatalog
    recallOnSelect: false,        // fire the bound recall action on select/confirm
    nowPlaying: false,            // mark the live/recalled row distinct from selection
    // --- The Components showcase's motion (utils/listboxMotion.js), drawn in Preview and the player ---
    pickFlash: false,             // the picked row flashing as the pick lands
    pickPulse: false,             // the picked row breathing while it is picked
    cascade: false,               // the rows arriving one after another as the panel opens
    demo: 'off',                  // off | browse | jump: in Preview only, never in a plug-in, never sent
  },

  /** Meter — a read-only, value-driven level meter (bar / vertical / arc). */
  Meter: {
    _type: 'Meter',
    orientation: 'horizontal',    // horizontal | vertical | arc
    // Value + range. In preview the value comes from valueSourceId (a range
    // control's live value); at runtime the bound `level` device port drives it.
    value: 0.72,                  // static/test value (in value units)
    valueMin: 0,
    valueMax: 1,
    valueSourceId: '',            // Core.id of a control whose value drives this meter
    scale: 'linear',             // linear | db
    dbFloor: -60,                 // dB at the bottom (scale = db)
    dbCeil: 6,                    // dB at the top
    // Fill styling.
    segments: 0,                  // 0 = continuous fill; N = N discrete LED segments
    segmentGap: 2,                // px gap between segments
    gradient: true,               // blend zone colours smoothly (vs hard steps)
    trackColour: 'FF1B1B1B',      // unlit background
    fillColour: 'FF39D98A',       // used when no zones are configured
    thickness: 0,                 // bar/arc thickness px (0 = fill the box)
    rounded: 3,                   // fill corner radius (bar)
    // Threshold zones (green → amber → red). Each lights from `from` (0..1) up.
    zones: [
      { from: 0.0, colour: 'FF39D98A' },
      { from: 0.7, colour: 'FFF2C94C' },
      { from: 0.9, colour: 'FFEB5757' },
    ],
    // Peak-hold marker.
    peakHold: false,
    peakHoldMs: 1200,             // hold before the marker starts falling
    peakDecayPerSec: 0.4,         // normalized units/sec the marker falls after hold
    peakColour: 'FFF2F2F2',
    // Scale ticks + labels.
    showTicks: false,
    tickCount: 4,
    showScaleLabels: false,       // print value/dB at the ticks
    // How a Label showing the reading prints it (utils/labelShows.js), and the scale's labels.
    valuePrecision: 0,
    valuePrefix: '',
    valueSuffix: '',
    // Arc geometry (orientation = arc): clockwise from 3 o'clock in SVG space.
    arcStart: 135,
    arcSweep: 270,
    // What moves it by itself (utils/meterMotion.js). A needle's ballistics, as drawn: ms to rise to
    // a new level and to fall back, and how far past it swings (0 to 0.5 of the move); 0 and 0, it
    // jumps. A test signal in Preview, so it moves with nothing connected: '' none, 'program',
    // 'sweep', 'bursts'; never in an exported plug-in.
    riseTime: 0,
    fallTime: 0,
    overshoot: 0,
    testSignal: '',
  },

  /** Macro — one knob driving many assignments (depth · curve · range) via fan-out. */
  Macro: {
    _type: 'Macro',
    value: 0.28,                  // knob position 0..1
    editable: true,
    showLanes: true,              // show the assignment lanes (vs knob only)
    showValues: true,             // per-lane live value readout
    label: 'Macro',
    // Value-scale divisions on the lane meters — same generator as the sliders.
    showDivisions: false,
    majorTickCount: 5,
    minorTickCount: 0,
    // Assignments: each maps the macro position to a bound device parameter with
    // its own depth (−1..1; sign = direction), curve and output range. Each slot
    // is a bindable port ("Destination").
    slots: [
      { id: 'm0', label: 'Filter Cutoff', depth: 1.0, curve: 'linear', min: 0, max: 1, enabled: true, colour: 'FF39D98A' },
      { id: 'm1', label: 'Reverb Mix', depth: 0.6, curve: 'linear', min: 0, max: 1, enabled: true, colour: 'FF5B9BD5' },
      { id: 'm2', label: 'Osc Detune', depth: -0.4, curve: 'linear', min: 0, max: 1, enabled: true, colour: 'FFF2C94C' },
      { id: 'm3', label: 'Drive', depth: 1.0, curve: 'exp', min: 0, max: 1, enabled: true, colour: 'FFF2994A' },
    ],
    // '' follows the set: every set but Graphite says 'set'. 'set' draws the control set's knob, as a
    // Knob on the same panel would be (utils/macroKnob.js); 'own' draws the Macro's dark knob in the
    // colours below.
    knobDesign: '',
    // Colours.
    knobColour: 'FF23232A',
    arcColour: 'FF5B9BD5',
    trackColour: 'FF0E0E12',
    labelColour: 'FFB9B9B9',
    // MOTION (utils/macroMotion.js; the Components showcase's Macro). Drawn in Preview and the player
    // only, never on the canvas and never sent. Knob: a glow along the ring, ticks lit round it, a trail
    // behind the pointer, the value thrown as a hand lets go.
    ringGlow: false,
    ringTicks: false,
    turnTrail: false,
    valueThrown: false,
    // Lanes: light running along each as it moves, each following the one above, its reach, its curve.
    laneFlow: false,
    cascade: false,
    reach: false,
    curveDot: false,
    // Links: a wire from the knob to each lane, a flash at an end, chevrons on a lane going back.
    wires: false,
    endFlash: false,
    reverseMarks: false,
    // The knob turned by itself in Preview: off | sweep | recall | wander. Drawn only, never sent, never
    // in an exported plug-in; a hand takes it over.
    demo: 'off',
  },

  /** Constellation — your preset library as a 2D map of stars; a probe recalls
   *  (snap) or morphs (blend) between them; links show sonic neighbours. */
  Constellation: {
    _type: 'Constellation',
    probeX: 0.5,                  // probe position 0..1
    probeY: 0.5,
    mode: 'blend',               // snap (recall nearest) | blend (morph)
    blendPower: 2,               // blend sharpness
    running: false,              // wander (auto-drift the probe)
    wanderRate: 0.08,            // wander cycles per second (free-running)
    syncToTransport: false,      // run the wander off the panel's Transport
    wanderBars: 8,               // wander cycle length in bars, when synced
    editable: true,              // drag the probe / stars in preview
    showLinks: true,             // constellation lines between similar presets
    linkCount: 2,                // k nearest neighbours per preset
    showField: true,
    showLabels: true,
    // Targets: the bindable dimensions each preset stores (target_N ports).
    targets: [
      { id: 'cutoff', label: 'Filter Cutoff', colour: 'FF39D98A' },
      { id: 'reso', label: 'Resonance', colour: 'FF5B9BD5' },
      { id: 'drive', label: 'Drive', colour: 'FF9B8AFF' },
    ],
    // Presets: stars on the map, each a patch (value per target).
    presets: [
      { id: 's0', label: 'Deep Pad', x: 0.2, y: 0.25, colour: 'FF5B9BD5', values: { cutoff: 0.2, reso: 0.3, drive: 0.1 } },
      { id: 's1', label: 'Warm Keys', x: 0.32, y: 0.5, colour: 'FF9B8AFF', values: { cutoff: 0.42, reso: 0.35, drive: 0.15 } },
      { id: 's2', label: 'Glass Bell', x: 0.72, y: 0.3, colour: 'FF39D98A', values: { cutoff: 0.72, reso: 0.2, drive: 0.2 } },
      { id: 's3', label: 'Bright Lead', x: 0.82, y: 0.68, colour: 'FFF2C94C', values: { cutoff: 0.9, reso: 0.55, drive: 0.6 } },
      { id: 's4', label: 'Screamer', x: 0.68, y: 0.85, colour: 'FFF2994A', values: { cutoff: 0.95, reso: 0.85, drive: 0.95 } },
      { id: 's5', label: 'Sub Bass', x: 0.18, y: 0.78, colour: 'FFEB5757', values: { cutoff: 0.15, reso: 0.5, drive: 0.4 } },
    ],
    // Colours.
    fieldColour: 'FF0C0C12',
    probeColour: 'FFF2C94C',
    linkColour: '332A6BA8',
    labelColour: 'FFB9B9B9',
    // MOTION (utils/constellationMotion.js; the Components showcase's Constellation). Drawn in Preview and
    // the player only, never on the canvas and never sent. Probe: its path, ripples, lines to every star
    // as heavy as each weighs, the recalled star flashing.
    probeTrail: false,
    probeRipple: false,
    blendLines: false,
    recallFlash: false,
    // Stars: twinkling, a halo as big as each one's share, the recalled star's name thrown.
    twinkle: false,
    weightHalo: false,
    nameThrown: false,
    // Output: a bar per target along the foot, light along the links.
    targetBars: false,
    linkPulse: false,
    // The probe moved by itself in Preview: off | drift | tour. Drawn only, never sent, never in an
    // exported plug-in; a hand on the probe or a star takes it over.
    demo: 'off',
  },

  /** Timbre — a 2D "sound map": axes are musical meanings, anchors are patches,
   *  and the puck blends them (inverse-distance) into every target's value. */
  Timbre: {
    _type: 'Timbre',
    x: 0.5,                       // puck position 0..1
    y: 0.5,
    power: 2,                     // blend sharpness (higher = anchors dominate sooner)
    editable: true,              // drag the puck / anchors in preview
    axisX: 'dark → bright',
    axisY: 'soft → aggressive',
    showField: true,             // heat/contour field
    showAnchors: true,
    showReadout: true,           // "N of M targets MIDI-addressable"
    // Morph targets: each a bindable dimension ("target_N" port). Anchors store a
    // value per target id; the puck blends them.
    targets: [
      { id: 'cutoff', label: 'Filter Cutoff', colour: 'FF39D98A' },
      { id: 'reso', label: 'Resonance', colour: 'FF5B9BD5' },
      { id: 'drive', label: 'Drive', colour: 'FF9B8AFF' },
    ],
    // Anchors: named patches placed on the pad, each with a value per target.
    anchors: [
      { id: 'a0', label: 'Deep Pad', x: 0.15, y: 0.2, colour: 'FF5B9BD5', values: { cutoff: 0.2, reso: 0.3, drive: 0.1 } },
      { id: 'a1', label: 'Screaming Lead', x: 0.85, y: 0.85, colour: 'FFF2994A', values: { cutoff: 0.95, reso: 0.8, drive: 0.9 } },
      { id: 'a2', label: 'Glass Bell', x: 0.85, y: 0.2, colour: 'FF39D98A', values: { cutoff: 0.7, reso: 0.2, drive: 0.2 } },
      { id: 'a3', label: 'Soft Keys', x: 0.15, y: 0.8, colour: 'FF9B8AFF', values: { cutoff: 0.45, reso: 0.4, drive: 0.05 } },
    ],
    // Colours.
    fieldColour: 'FF0C0C12',
    puckColour: 'FFF2C94C',
    labelColour: 'FFB9B9B9',
    // MOTION (utils/timbreMotion.js; the Components showcase's Timbre). Drawn in Preview and the player
    // only, never on the canvas and never sent. Puck: its path, ripples, its glow in the blend's colours,
    // lines to the axes.
    puckTrail: false,
    puckRipple: false,
    puckTint: false,
    crosshair: false,
    // Anchors: lines as heavy as each weighs, each swelling with its share, the leader's name thrown.
    weightLines: false,
    anchorSwell: false,
    nameThrown: false,
    // Output: a bar per target, a ring round the puck shared by the blend.
    targetBars: false,
    blendRing: false,
    // The puck moved by itself in Preview: off | wander | visit. Drawn only, never sent, never in an
    // exported plug-in; a hand on the puck or an anchor takes it over.
    demo: 'off',
  },

  /** Router — shape an incoming signal (mod wheel / aftertouch / breath / a linked
   *  control) through a transfer curve, then fan it to many device parameters. */
  Router: {
    _type: 'Router',
    source: 'modwheel',          // ROUTER_INPUT_SOURCES id
    sourceControlId: '',         // when source = 'link': the on-panel control to follow
    inputChannel: 0,             // MIDI sources: channel to watch (0 = omni)
    ccNumber: 1,                 // when source = 'cc': the controller number
    polyMode: 'highest',         // per-note aftertouch → one value: highest | last
    testInput: 0.5,              // fallback when that controller hasn't been seen (0..1)
    invert: false,               // flip the input before the curve
    deadzone: 0,                 // low-end dead-zone 0..1 (rescales the rest)
    editable: true,              // drag the transfer-curve nodes in preview
    showGrid: true,
    // Value-scale divisions on the destination meters — same generator as sliders.
    showDivisions: false,
    majorTickCount: 5,
    minorTickCount: 0,
    // Transfer curve: normalized breakpoints (x = shaped input, y = output).
    curve: [
      { id: 'c0', x: 0, y: 0, curve: 'linear' },
      { id: 'c1', x: 0.5, y: 0.4, curve: 'scurve' },
      { id: 'c2', x: 1, y: 1, curve: 'linear' },
    ],
    // Destinations: each maps the shaped value to a bound parameter with its own
    // depth (−1..1; sign = direction) + output range. Each is a bindable port.
    destinations: [
      { id: 'r0', label: 'Filter Cutoff', depth: 1.0, min: 0, max: 1, enabled: true, colour: 'FF39D98A' },
      { id: 'r1', label: 'LFO Depth', depth: 0.6, min: 0, max: 1, enabled: true, colour: 'FF5B9BD5' },
      { id: 'r2', label: 'Drive', depth: 0.3, min: 0, max: 1, enabled: true, colour: 'FF9B8AFF' },
    ],
    // Colours.
    curveColour: 'FF39D98A',
    inputColour: 'FFF2C94C',
    fieldColour: 'FF0A0A0F',
    gridColour: '18FFFFFF',
    labelColour: 'FFB9B9B9',
    // MOTION (utils/routerMotion.js; the Components showcase's Router). Drawn in Preview and the player
    // only, never on the canvas and never sent. Input: its last two seconds, the source's lamp, its value.
    inputHistory: false,
    sourceLamp: false,
    inputValue: false,
    // Curve: the output's path, the curve lit to the input, a node flashing as the input passes it.
    curveTrace: false,
    curveGlow: false,
    nodeFlash: false,
    // Lanes: wires lit by the flow, each lane's peak held, each lane glowing.
    laneWires: false,
    peakHold: false,
    laneGlow: false,
    // The input moved by itself in Preview: off | sweep | breath. Drawn only, never sent, never in an
    // exported plug-in; a hand on a node, or a real controller, takes it over.
    demo: 'off',
  },

  /** Turing — a looping shift-register of stepped values you can lock or let
   *  mutate; emits the current step's value, a gate and its inverse (fan-out). */
  Turing: {
    _type: 'Turing',
    phase: 0,                     // global loop clock 0..1 (advanced by the ticker)
    running: true,               // advance the sequence in preview / player
    rate: 2,                      // steps per second (free-running)
    syncToTransport: false,       // clock the sequence off the Transport
    division: '1/8',              // step length when synced
    length: 8,                    // loop length in steps
    randomness: 0.25,            // 0 = locked loop, 1 = new value every step
    quantizeLevels: 0,           // 0 = continuous; ≥2 = snap values to N levels
    gateThreshold: 0.5,          // gate port fires when a step ≥ this
    editable: true,              // drag step bars to seed/edit the sequence
    showGate: true,
    // Value-scale divisions — the same major/minor tick generator the sliders use.
    showDivisions: false,
    majorTickCount: 5,           // major division lines across the value range
    minorTickCount: 0,           // minor lines between each pair of majors
    // The register — one value 0..1 per step (a musical-ish seed sequence).
    steps: [0.2, 0.8, 0.5, 1.0, 0.35, 0.65, 0.1, 0.9],
    // Colours.
    barColour: 'FF39D98A',
    headColour: 'FFF2C94C',
    fieldColour: 'FF0E0E13',
    labelColour: 'FFB9B9B9',
    // MOTION (utils/turingMotion.js; the Components showcase's Turing machine). Drawn in Preview and the
    // player only, never on the canvas and never sent. Step: the step playing glowing, flashing, the steps
    // just played lit behind it, each value thrown up as it plays.
    headGlow: false,
    stepFlash: false,
    headTrail: false,
    valueThrown: false,
    // Chance: a step that changes flashing, its old height a ghost; how locked the loop is; the seam.
    changeFlash: false,
    changeGhost: false,
    lockMeter: false,
    loopSeam: false,
    // Gate: its light flashing as a step opens it, the threshold across the bars, a ring as it opens.
    gateFlash: false,
    thresholdLine: false,
    gateRing: false,
    // The register drawn by itself in Preview: off | seed | drift. Drawn only, never sent, never in an
    // exported plug-in; a hand on the bars takes it over.
    demo: 'off',
  },

  /** Looper — record your own control motion as a loopable clip that replays into
   *  a device parameter on the clock. Each lane is a bindable fan-out port. */
  Looper: {
    _type: 'Looper',
    phase: 0,                     // global loop clock 0..1 (advanced by the ticker)
    running: true,               // play the loops in preview / player
    loopSeconds: 4,              // loop length (seconds, free-running)
    syncToTransport: false,      // take the loop length from the Transport
    loopBars: 2,                 // loop length in bars, when synced
    editable: true,              // allow recording / scrubbing in preview
    showPlayhead: true,
    showGrid: true,
    quantizeLoop: false,         // snap the loop length to whole beats (visual aid)
    // Value-scale divisions — the same major/minor tick generator the sliders use.
    showDivisions: false,
    majorTickCount: 5,
    minorTickCount: 0,
    // Lanes: each records a value-over-loop gesture (sorted {t,v} points, 0..1),
    // emitted live via its bindable "Lane N" port. `rest` = value when empty.
    lanes: [
      { id: 'g0', label: 'Filter Cutoff', points: [], rest: 0, enabled: true, colour: 'FF39D98A' },
      { id: 'g1', label: 'Resonance', points: [], rest: 0, enabled: true, colour: 'FF5B9BD5' },
    ],
    // Colours.
    laneColour: 'FF0E0E13',
    gridColour: '22FFFFFF',
    playheadColour: 'FFFFFFFF',
    labelColour: 'FFB9B9B9',
    // MOTION (utils/looperMotion.js; the Components showcase's Looper). Drawn in Preview and the player
    // only, never on the canvas and never sent. Loop: the lanes flashing as it comes round, a wash behind
    // the playhead, the part played this lap lit, lamps counting the laps.
    lapFlash: false,
    playheadTrail: false,
    playedLit: false,
    lapLamps: false,
    // Curve: the bead glowing by its value, each lane's value as a number, a spark where a curve turns,
    // a level at each lane's end.
    beadGlow: false,
    readout: false,
    peakSpark: false,
    level: false,
    // Record: the lane being recorded rimmed in red, the pen and its last stroke, the old take fading.
    recGlow: false,
    penTrail: false,
    takeSwap: false,
    // Takes drawn by themselves in Preview: off | draw | shapes. Drawn only, never stored or sent, never
    // in an exported plug-in; a hand that records takes it over.
    demo: 'off',
  },

  /** ChordPad — PLAYS the synth: key/scale-aware pads that emit MIDI notes.
   *  Two layouts: wheel (circle of fifths) or grid. Not a parameter control. */
  ChordPad: {
    _type: 'ChordPad',
    layout: 'wheel',              // wheel (circle of fifths) | grid
    mode: 'chords',               // chords | notes
    key: 0,                       // tonic pitch class (0 = C)
    scale: 'major',               // see SCALES in chordPadLayout.js
    // Follow the panel's key instead of this one. Off by default so nothing existing starts
    // re-harmonising; turning it on lets one control change the whole panel's key at once.
    // A BROADCAST, not an indirection: the panel key is written into `key`/`scale` above,
    // so every renderer, editor and export keeps reading exactly what it always did.
    // See utils/panelKey.js.
    followPanelKey: false,
    chordType: 'triad',           // triad | seventh
    voicing: 'close',             // close | spread | drop2
    inversion: 0,
    baseOctave: 4,                // tonic octave (4 → middle C)
    octave: 0,                    // transpose in octaves
    noteSpan: 2,                  // notes mode: octaves of scale notes
    velocity: 96,
    channel: 1,                   // MIDI channel 1-16
    strumMs: 0,                   // stagger between chord notes (0 = block chord)
    latch: false,                 // pads stay held until tapped again
    editable: true,               // play the pads in preview
    showPiano: true,              // the sounding-notes keyboard strip
    showRomans: true,             // roman numerals on the pads
    gridCols: 4,
    // Note input echo: light the pads from INCOMING MIDI, so the pad doubles as
    // a chord analyser. echoChannel 0 = omni.
    echo: false,
    echoChannel: 0,
    echoColour: 'FF39D98A',
    // Colours.
    fieldColour: 'FF101017',
    padColour: 'FF171720',
    inKeyColour: 'FF5B9BD5',
    tonicColour: 'FFF2C94C',
    minorColour: 'FF9B8AFF',
    labelColour: 'FFB9B9B9',
    // MOTION (utils/chordArpMotion.js; the Components showcase's Chord Pad and Arp). Drawn in Preview
    // and the player only, never on the canvas and never sent: a held chord's pad blooming, its keys
    // lit one by one, a needle in the wheel's hub turning to it, lines from its pad to its keys, its
    // name or numeral thrown up.
    bloom: false,
    strumLight: false,
    needle: false,
    voiceLines: false,
    chordThrown: false,
    romanThrown: false,
    // A progression played on the pads by itself in Preview: off | progression. Drawn only, never
    // sent, never in an exported plug-in; a hand takes it over.
    demo: 'off',
  },

  /** Arp — PLAYS the synth: walks a set of held notes on the clock. Notes come
   *  from its own key/scale chord, or from a linked Chord Pad. Not a parameter
   *  control, so (like ChordPad) it carries no DeviceBindings. */
  Arp: {
    _type: 'Arp',
    running: true,
    source: 'chord',              // chord (its own) | link (a Chord Pad) | input (MIDI in)
    linkId: '',                   // control id of the Chord Pad to follow
    inputChannel: 0,              // source 'input': MIDI channel to watch (0 = omni)
    pattern: 'up',                // see ARP_PATTERNS in arpLayout.js
    rate: 6,                      // steps per second (free-running)
    syncToTransport: false,       // follow the panel's Transport instead of `rate`
    division: '1/16',             // step length when synced (see DIVISIONS)
    octaves: 1,                   // repeat the note set upward
    gate: 0.6,                    // note length as a fraction of the step
    swing: 0,                     // 0 = straight, 1 = max shuffle (delays odd steps)
    // Whose swing a SYNCED arp plays: the Transport's ('transport') or `swing` above ('own'). A
    // free-running arp always plays its own (arpLayout.effectiveSwing). The inspector's "Swing from"
    // set it before it was a default here; absent, it read as 'transport', which this keeps.
    swingSource: 'transport',
    latch: false,                 // keep arpeggiating after the source releases
    // Its own chord (source = 'chord').
    key: 0,                       // tonic pitch class (0 = C)
    scale: 'minor',
    // Follow the panel's key instead of this one. Off by default so nothing existing starts
    // re-harmonising; turning it on lets one control change the whole panel's key at once.
    // A BROADCAST, not an indirection: the panel key is written into `key`/`scale` above,
    // so every renderer, editor and export keeps reading exactly what it always did.
    // See utils/panelKey.js.
    followPanelKey: false,
    degree: 0,                    // scale degree the chord is built on
    chordType: 'triad',           // triad | seventh
    baseOctave: 3,
    velocity: 96,
    channel: 1,                   // MIDI channel 1-16
    // Euclidean rest pattern + hand mutes.
    euclidEnabled: false,
    euclidSteps: 8,
    euclidPulses: 5,
    euclidRotate: 0,
    mutes: [],                    // step indices silenced by hand
    editable: true,               // click a step to mute it in preview
    showNotes: true,              // note names in the step cells
    showHeader: true,             // the pattern / rate / source strip
    phase: 0,
    // Colours.
    fieldColour: 'FF101017',
    stepColour: 'FF5B9BD5',
    headColour: 'FFF2C94C',
    restColour: 'FF2A2A34',
    labelColour: 'FFB9B9B9',
    // MOTION (utils/chordArpMotion.js; the Components showcase's Chord Pad and Arp). Drawn in Preview
    // and the player only, never on the canvas and never sent: the head gliding, the steps just played
    // fading behind it, its cell popping, its note lit for its gate, its name thrown up.
    glide: false,
    comet: false,
    stepPop: false,
    gateLight: false,
    noteThrown: false,
    // The notes walked by itself in Preview while it is not running: off | walk. Drawn only, never
    // sent, never in an exported plug-in; Running plays for real.
    demo: 'off',
  },

  /** NoteRibbon — PLAYS the synth: a strip you slide along for pitch. Scale-snap,
   *  chromatic, or continuous glide via pitch bend. Like ChordPad/Arp it emits
   *  notes rather than driving a parameter, so it has no DeviceBindings. */
  NoteRibbon: {
    _type: 'NoteRibbon',
    mode: 'snap',                 // snap (in-key only) | chromatic | glide (pitch bend)
    orientation: 'horizontal',    // horizontal | vertical
    key: 0,                       // tonic pitch class (0 = C)
    scale: 'major',
    // Follow the panel's key instead of this one. Off by default so nothing existing starts
    // re-harmonising; turning it on lets one control change the whole panel's key at once.
    // A BROADCAST, not an indirection: the panel key is written into `key`/`scale` above,
    // so every renderer, editor and export keeps reading exactly what it always did.
    // See utils/panelKey.js.
    followPanelKey: false,
    baseNote: 48,                 // lowest note on the strip (C3)
    octaves: 2,                   // how far the strip reaches
    bendRange: 2,                 // glide: semitones, MUST match the synth's setting
    velocity: 96,
    velocityFrom: 'fixed',        // fixed | position (across the strip)
    channel: 1,                   // MIDI channel 1-16
    modAxis: 'none',              // none | cc — the cross axis as an expression dimension
    modCc: 1,                     // which CC that axis sends (1 = mod wheel)
    latch: false,                 // the note keeps sounding after release
    editable: true,               // play the strip in preview
    showNames: true,              // note names on the zones
    showHeader: true,             // key / mode / current-note strip
    // Note input echo: light the zones from INCOMING MIDI (0 = omni channel).
    echo: false,
    echoChannel: 0,
    echoColour: 'FF39D98A',
    // Colours.
    fieldColour: 'FF101017',
    zoneColour: 'FF171720',
    inKeyColour: 'FF5B9BD5',
    rootColour: 'FFF2C94C',
    touchColour: 'FFF2C94C',
    labelColour: 'FFB9B9B9',
    // MOTION (utils/noteRibbonMotion.js; the Components showcase's Note Ribbon). Drawn in Preview and
    // the player only, never on the canvas and never sent. The touch: the zone under it lit, a trail of
    // where it slid, a ring where it landed, the bubble rising while held.
    zoneGlow: false,
    trail: false,
    ripple: false,
    lift: false,
    // The notes: each one's name thrown up, the scale's degrees under its zones, the interval from the
    // note before, the zones just played glowing as they fade.
    noteThrown: false,
    scaleDegrees: false,
    interval: false,
    afterglow: false,
    // A bubble with the note (and its cents, gliding) on the touch; in snap mode the touch drawn pulling
    // to its zone's centre.
    pitchBubble: false,
    snapPull: false,
    // A finger on the strip by itself in Preview: off | melody | glide | arpeggio. Drawn only, never
    // sent, never in an exported plug-in; a hand takes it over.
    demo: 'off',
  },

  /** DrumPads — PLAYS the synth: a grid of fixed-note trigger pads (the MPC/Push
   *  idiom). Every pad is pinned to one note, with choke groups and velocity from
   *  the strike position. No DeviceBindings — it emits notes. */
  DrumPads: {
    _type: 'DrumPads',
    rows: 4,
    cols: 4,
    map: 'gm',                    // gm (GM drum kit) | chromatic | custom
    baseNote: 36,                 // pad 1's note (36 = GM Bass Drum 1)
    origin: 'bottomLeft',         // bottomLeft (hardware) | topLeft (reading order)
    mode: 'momentary',            // momentary | oneShot | toggle
    gateMs: 60,                   // one-shot: how long the note is held
    velocity: 100,
    velocityFrom: 'fixed',        // fixed | position (top of the pad = harder)
    channel: 10,                  // GM percussion channel
    editable: true,               // play the pads in preview
    showNotes: true,              // the MIDI note number on each pad
    showLabels: true,             // the drum name on each pad
    showHeader: true,             // map / channel / last-hit strip
    // Note input echo: light the pads from INCOMING MIDI, so the grid doubles as
    // a monitor for whatever a sequencer is playing (0 = omni channel).
    echo: false,
    echoChannel: 0,
    echoColour: 'FF39D98A',
    // CORNER ZONES — a strike inside a corner of a pad does something other than
    // a plain hit, which is the hardware idiom where the rim carries a second
    // vocabulary. Grid-level on purpose: a corner is a gesture the hand learns
    // once, and per-pad corners would make the same movement mean different
    // things on neighbouring pads. Screen corners, so `origin` does not turn them.
    zones: false,
    cornerSize: 0.28,             // fraction of the pad each corner claims
    cornerTopLeft: 'none',
    cornerTopRight: 'none',
    cornerBottomLeft: 'none',
    cornerBottomRight: 'none',
    flamMs: 22,                   // how early a flam's grace note lands
    ghostVelocity: 0.35,          // a ghost strike, as a fraction of the hit
    // ROLL — a pad restrikes for as long as it is on, which is the drag/buzz
    // roll a finger does on hardware. Per-pad rather than a grid mode: a kick
    // that rolled every time you leant on it would be unplayable. Rate is
    // MUSICAL so a roll stays in time when the tempo moves; rollHz is the
    // free-running fallback for a panel with no transport to follow.
    rollRate: '1/16',
    rollSync: true,
    rollHz: 8,
    rollDelay: 0,                 // ms before the first repeat; 0 starts at once
    // Repeats at this fraction of the opening strike, so the first hit reads as
    // an accent and the roll sits under it rather than machine-gunning flat.
    rollVelocity: 0.75,
    // Per-pad overrides — index-aligned, sparse. Each may set label, note,
    // colour (AARRGGBB), choke (0 = none) and roll. Anything omitted falls back
    // to the generated map, so renaming one pad doesn't mean writing all sixteen.
    pads: [],
    padForm: 'rect',
    padLayout: 'grid',
    padAppearance: 'flat',
    padRadius: 6,
    // Colours.
    fieldColour: 'FF101017',
    padColour: 'FF171720',
    accentColour: 'FF5B9BD5',
    hitColour: 'FFF2C94C',
    labelColour: 'FFB9B9B9',
    // MOTION (utils/drumPadMotion.js; the Components showcase's Drum Pads). Drawn in Preview and the
    // player only, never on the canvas and never sent. A strike: a flash, a ripple from where it was
    // struck, the pad sinking, light spilling onto its neighbours.
    flash: false,
    ripple: false,
    press: false,
    splash: false,
    // Light: a held pad as bright as it was struck, a glow after it is let go, heat by how often it is
    // struck, a pad cut by its choke group pinched out.
    velocityLight: false,
    afterglow: false,
    heat: false,
    chokeSnuff: false,
    // Rolls and flams: each restrike strobes; a flam's grace note is a ghost before the hit.
    rollStrobe: false,
    flamFlash: false,
    // Words: the drum's name or the velocity thrown up off the pad; the header's last hit slides in.
    nameThrown: false,
    velocityThrown: false,
    headerTicker: false,
    // A groove struck by itself in Preview: off | rock | breakbeat | four. Drawn only, never sent,
    // never in an exported plug-in; a hand takes it over.
    demo: 'off',
  },

  /** Panic — silence everything: the notes this panel is holding, the echoed
   *  note display, and whatever the SYNTH is still holding after a lost
   *  note-off. Emits MIDI, so no DeviceBindings. */
  Phrase: {
    _type: 'Phrase',
    running: true,
    // Rows are scale DEGREES by default: a pattern is a shape, so changing key
    // transposes it and changing scale re-harmonises it, and neither can make a
    // wrong note. 'chromatic' turns it into a plain piano roll.
    mode: 'degree',
    key: 0,                      // tonic pitch class (0 = C)
    scale: 'minor',
    // Follow the panel's key instead of this one. Off by default so nothing existing starts
    // re-harmonising; turning it on lets one control change the whole panel's key at once.
    // A BROADCAST, not an indirection: the panel key is written into `key`/`scale` above,
    // so every renderer, editor and export keeps reading exactly what it always did.
    // See utils/panelKey.js.
    followPanelKey: false,
    baseOctave: 3,               // row 0 = the tonic at this octave
    transpose: 0,                // semitones, applied after the row → pitch map
    steps: 16,
    rows: 8,
    direction: 'forward',        // forward | reverse | pingpong | random
    seed: 0,                     // makes 'random' repeatable
    channel: 1,
    velocity: 100,               // the default a cell uses when it has none
    gate: 0.8,                   // note length as a fraction of the step
    swing: 0,                    // 0 = straight, 1 = max shuffle (delays odd steps)
    rate: 8,                     // steps per second (free-running)
    syncToTransport: false,
    division: '1/16',            // step length when synced
    accentEvery: 4,              // draw a bar line every N steps
    patterns: [],                // stored patterns, for the song chain
    chain: [],                   // { slot, repeats } — see songChain.js
    chainOn: false,
    chainLoop: true,
    // Sparse map keyed "step:row" — resizing the grid never destroys anything.
    pattern: {
      '0:0': { velocity: null, tie: false },
      '1:0': { velocity: null, tie: true },
      '4:0': { velocity: null, tie: false },
      '6:2': { velocity: null, tie: false },
      '7:4': { velocity: null, tie: false },
      '10:2': { velocity: 80, tie: false },
      '11:2': { velocity: null, tie: true },
      '14:0': { velocity: null, tie: false },
    },
    editable: true,              // click cells in preview
    showHeader: true,
    showGutter: true,            // the degree/pitch labels down the left
    // Colours.
    faceColour: 'FF141420',
    cellColour: 'FF20202C',
    noteColour: 'FF39D98A',
    playColour: 'FFF2C94C',
    labelColour: 'FFB9B9B9',
    // MOTION (utils/phraseMotion.js; the Components showcase's Phrase). Drawn in Preview and the player
    // only, never on the canvas and never sent. Play: the column lit, notes flashing, a trail, names thrown.
    columnGlow: false,
    noteFlash: false,
    headTrail: false,
    noteThrown: false,
    // Shape: the contour, the sounding rows' labels lit, bar lines flashing, velocities in the cells.
    contour: false,
    rowLight: false,
    barFlash: false,
    velocityBars: false,
    // A pattern drawn by itself in Preview: off | compose | transpose. Drawn only, never played, never in
    // an exported plug-in; a hand painting the grid takes it over.
    demo: 'off',
  },

  Setlist: {
    _type: 'Setlist',
    index: 0,
    wrap: false,                 // the end of the list stays put — see the docs
    channel: 1,                  // where program change is sent
    sendProgram: true,
    recallValues: true,
    recallTempo: true,           // a scene's bpm drives the Transport
    // The footswitch. Rising edge only: a momentary pedal sends 127 then 0, and
    // acting on both steps the setlist twice per press.
    footEnabled: true,
    footCc: 64,
    footChannel: 0,              // 0 = any
    footThreshold: 64,
    footAction: 'next',          // next | prev | goto
    footBackCc: null,            // a second pedal for "previous"; null = none
    crossfadeMs: 0,              // 0 = values snap, which is what a scene change means
    // Which panel paths a capture stores. Explicit, never "everything" — the
    // setlist's own index is a panel value too.
    capturePaths: [],
    scenes: [
      { id: 'scene_1', name: 'Opener', note: '', values: {}, program: null, bankMsb: null, bankLsb: null, bpm: null, enabled: true, colour: '', ccs: [], sysex: [] },
      { id: 'scene_2', name: 'Ballad', note: '', values: {}, program: null, bankMsb: null, bankLsb: null, bpm: null, enabled: true, colour: '', ccs: [], sysex: [] },
      { id: 'scene_3', name: 'Closer', note: '', values: {}, program: null, bankMsb: null, bankLsb: null, bpm: null, enabled: true, colour: '', ccs: [], sysex: [] },
    ],
    editable: true,              // click a row to jump to it in preview
    showHeader: true,
    rowHeight: 18,
    // Colours.
    faceColour: 'FF141420',
    rowColour: 'FF20202C',
    currentColour: 'FF56CCF2',
    textColour: 'FFE8E8EE',
    labelColour: 'FFB9B9B9',
    // MOTION (utils/setlistMotion.js; the Components showcase's Setlist). Drawn in Preview and the player
    // only, never on the canvas and never sent. Change: the highlight sliding, a flash, the name thrown,
    // the header's lamp.
    slide: false,
    changeFlash: false,
    nameThrown: false,
    changeLamp: false,
    // Ahead: the scene up next lit, a bar of how far through the set, a beat at the scene's tempo.
    upNext: false,
    progress: false,
    tempoPulse: false,
    // The setlist moved by itself in Preview: off | step | jump. Drawn only, never a scene recalled, never
    // in an exported plug-in; a hand on a row takes it over.
    demo: 'off',
  },

  Harmoniser: {
    _type: 'Harmoniser',
    mode: 'diatonic',            // diatonic (in key) | memory (fixed shape)
    key: 0,
    scale: 'major',
    // Follow the panel's key instead of this one. Off by default so nothing existing starts
    // re-harmonising; turning it on lets one control change the whole panel's key at once.
    // A BROADCAST, not an indirection: the panel key is written into `key`/`scale` above,
    // so every renderer, editor and export keeps reading exactly what it always did.
    // See utils/panelKey.js.
    followPanelKey: false,
    size: 3,                     // notes in the diatonic stack (3 = triad)
    shape: [0, 4, 7],            // memory mode: semitones from the played note
    voicing: 'close',            // close | open | drop2
    inversion: 0,
    octaveSpread: 0,             // move the added voices by whole octaves
    keepPlayed: true,            // sound the note you played as well as the harmony
    maxVoices: 6,
    outOfKey: 'pass',            // pass | nearest | mute — see the docs, no answer is obvious
    degreeChords: {},            // per-degree override: { "5": [0,5,7] } makes the vi a sus4
    voiceLeading: 'off',         // off | closest | smooth — off by default, see the docs
    strumMs: 0,                  // spread the chord over this many ms
    strumDirection: 'up',        // up | down
    forwardBend: false,          // pass input pitch bend to the chord's channel
    forwardPressure: false,      // …and channel aftertouch
    inputChannel: 0,             // 0 = any
    channel: 1,                  // the channel the chord goes out on
    velocity: 0,                 // 0 = follow the played velocity
    editable: true,              // click the keyboard to audition
    showHeader: true,
    displayLow: 48,              // the keyboard's resting range when nothing sounds
    displaySpan: 24,
    // Colours.
    faceColour: 'FF141420',
    whiteColour: 'FFE8E8EE',
    blackColour: 'FF1A1A22',
    playedColour: 'FFF2C94C',    // the key you pressed
    addedColour: 'FFBB6BD9',     // the notes the harmoniser added
    labelColour: 'FFB9B9B9',
    // MOTION (utils/harmoniserMotion.js; the Components showcase's Harmoniser). Drawn in Preview and the
    // player only, never on the canvas and never sent. Chord: the added notes blooming, arcs, the name
    // thrown, the intervals.
    bloom: false,
    arcs: false,
    nameThrown: false,
    intervals: false,
    // Keys: the sounding keys glowing, a released chord fading, the note names.
    keyGlow: false,
    releaseFade: false,
    noteNames: false,
    // Notes played by themselves in Preview: off | melody | scale. Drawn only, never sent, never in an
    // exported plug-in; a key down takes it over.
    demo: 'off',
  },

  Recorder: {
    _type: 'Recorder',
    state: 'idle',               // idle | armed | recording | overdub
    playing: true,               // the loop plays back when not recording
    source: 'both',              // input | panel | both — where notes are captured from
    once: false,                 // stop after one pass instead of layering
    countIn: 0,                  // bars to wait after arming before capturing
    slot: 0,                     // which take slot is live
    slots: [],                   // stored takes — a copy in each direction
    chain: [],                   // { slot, repeats } — the same engine the Phrase uses
    chainOn: false,
    chainLoop: true,
    syncToTransport: false,
    bars: 2,                     // loop length when synced
    seconds: 4,                  // loop length free-running
    channel: 1,                  // the channel playback sends on
    transpose: 0,
    velocityScale: 1,
    // Quantise. Strength is partial on purpose — full snap makes a human take
    // sound like a step sequencer, and the Phrase Sequencer is better at that.
    grid: 16,
    quantizeStrength: 0,         // 0 = keep the feel exactly as played
    quantizeLength: false,
    key: 0,
    scale: 'minor',
    // Follow the panel's key instead of this one. Off by default so nothing existing starts
    // re-harmonising; turning it on lets one control change the whole panel's key at once.
    // A BROADCAST, not an indirection: the panel key is written into `key`/`scale` above,
    // so every renderer, editor and export keeps reading exactly what it always did.
    // See utils/panelKey.js.
    followPanelKey: false,
    snapToScale: false,          // pitch-correct the take into the key
    take: { events: [], pending: {} },
    editable: true,              // click the roll to arm/record in preview
    showHeader: true,
    showGutter: true,            // the pitch labels down the left
    minSpan: 12,                 // the roll never shows fewer rows than this
    gridDivisions: 0,            // 0 = derive from bars
    // Colours.
    faceColour: 'FF141420',
    noteColour: 'FF56CCF2',
    recordColour: 'FFEB5757',
    playheadColour: 'FFF2C94C',
    labelColour: 'FFB9B9B9',
    // MOTION (utils/recorderMotion.js; the Components showcase's Recorder). Drawn in Preview and the
    // player only, never on the canvas and never a note sent. Playback: each note lit as it plays, a glow
    // along the playhead, each note's name thrown as it starts, its row lit in the gutter.
    noteFlash: false,
    headGlow: false,
    noteThrown: false,
    rowLight: false,
    // Record: the face rimmed in red while recording, a note's bright tip, older passes fading, the count-in.
    recPulse: false,
    inkTip: false,
    passFade: false,
    countInBig: false,
    // Take: a velocity stalk under each note, the melody's contour, the roll flashing at the seam.
    velocityStalks: false,
    contour: false,
    seamFlash: false,
    // A take played or recorded by itself in Preview: off | play | record. Drawn only, never a note sent,
    // never in an exported plug-in; a hand that arms the recorder takes it over.
    demo: 'off',
  },

  SplitZone: {
    _type: 'SplitZone',
    inputChannel: 0,             // MIDI channel to listen on (0 = omni)
    unmatched: 'drop',           // notes no zone claims: drop | pass
    passChannel: 1,              // …and the channel to pass them on
    lowNote: 36,                 // drawn keyboard range (snapped to white keys)
    highNote: 96,
    // Zones may OVERLAP — that is how you layer. A note in two zones is sent
    // twice, on two channels, with two transpositions.
    zones: [
      // velSwitchLow/High gate the INPUT (does this zone answer a note played
      // that hard); velLow/High scale the OUTPUT. ccMode/ccList/sustain decide
      // which controllers the zone forwards — sustain has its own switch because
      // it is the one everybody wants per-zone.
      { id: 'z0', label: 'Bass', lowNote: 36, highNote: 59, channel: 1, transpose: -12,
        curve: 'linear', velLow: 1, velHigh: 127, fixedVelocity: 100,
        velSwitchLow: 1, velSwitchHigh: 127, ccMode: 'all', ccList: [], sustain: true,
        bendMode: 'lastPlayed', pressureMode: 'lastPlayed', polyPressure: true,
        enabled: true, colour: 'FF5B9BD5' },
      { id: 'z1', label: 'Lead', lowNote: 60, highNote: 96, channel: 2, transpose: 0,
        curve: 'linear', velLow: 1, velHigh: 127, fixedVelocity: 100,
        velSwitchLow: 1, velSwitchHigh: 127, ccMode: 'all', ccList: [], sustain: true,
        bendMode: 'lastPlayed', pressureMode: 'lastPlayed', polyPressure: true,
        enabled: true, colour: 'FF39D98A' },
    ],
    editable: true,              // drag split points; click the keys to audition
    showHeader: true,
    showLabels: true,            // zone names on the bands
    showGaps: true,              // mark keys no zone claims
    // Colours.
    faceColour: 'FF141420',
    whiteColour: 'FFE8E8EE',
    blackColour: 'FF1A1A22',
    litColour: 'FFF2C94C',
    gapColour: 'FF3A3A46',
    labelColour: 'FFB9B9B9',
    // MOTION (utils/splitZoneMotion.js; the Components showcase's Split Zone). Drawn in Preview and the
    // player only, never on the canvas and never sent. Route: lines to the zone, its band flashing, its
    // channel thrown, where a transposed note lands.
    routeLines: false,
    bandFlash: false,
    channelThrown: false,
    landing: false,
    // Zones: the split points marked, the keys tinted, each band's count.
    edgeMarks: false,
    zoneTint: false,
    bandCounts: false,
    // Moved by itself in Preview: off | play | split. Drawn only, never sent, never in an exported plug-in;
    // a key down or a split point held takes it over.
    demo: 'off',
  },

  // A Progress bar's motion (utils/progressMotion.js; the Components showcase's Progress bar), drawn by the
  // meter's renderer in Preview and the player. A Progress bar sends nothing.
  // A Group's or a Container's motion (utils/frameMotion.js; the Components showcase's Group and Container),
  // drawn in Preview and the player only: a light round the border, brackets, a glow, the frame lit while a
  // hand is inside, what it holds arriving one after another. At these defaults this section is nothing at all.
  Frame: {
    _type: 'Frame',
    accentColour: 'FF5B9BD5',     // the light's, the brackets', the glow's
    trace: false,                 // a light running round the border
    brackets: false,              // brackets drawn in at the corners as the panel opens
    glow: false,                  // the border glowing, breathing
    lit: false,                   // the frame lit while a hand is on something inside it
    cascade: false,               // what it holds arriving one after another as the panel opens
    demo: 'off',                  // off | spotlight: a light from control to control, in Preview only
  },

  // An Image's motion (utils/imageMotion.js; the Components showcase's Image), drawn in Preview and the
  // player only: the picture drifting, developing or wiped on, a sheen, a tilt toward a hand. An Image sends
  // nothing, and at these defaults this section is nothing at all.
  Image: {
    _type: 'Image',
    drift: false,                 // slowly zooming and panning across
    develop: false,               // from grey, soft and pale to itself as the panel opens
    reveal: false,                // wiped on as the panel opens
    sheen: false,                 // a sheen sweeping across now and then
    tilt: false,                  // tilting toward the pointer, a glare where it is
    demo: 'off',                  // off | look: a hand going round, in Preview only, never in a plug-in
  },

  Progress: {
    _type: 'Progress',
    stripes: false,               // stripes running along the fill
    shimmer: false,               // a light sweeping along the fill now and then
    doneFlash: false,             // the bar flashing as it fills
    milestones: false,            // a mark at each quarter, lit as the fill passes it
    percent: false,               // the percentage riding at the fill's end
    demo: 'off',                  // off | load | stages: in Preview only, as a test signal, never in a plug-in
  },

  // A Number's or a Range's motion (utils/spinnerMotion.js; the Components showcase's Number and Range),
  // drawn over the spinner in Preview and the player, never sent. Its fields are native fields in Preview,
  // where the text engine cannot cut the letters, so what plays as the value changes is drawn round them.
  Spinner: {
    _type: 'Spinner',
    fieldFlash: false,            // the field flashing as the value changes
    oldValue: false,              // the old number floating away the way the value went
    riseGlow: false,              // the field's edge on that side glowing
    stepFlash: false,             // the stepper the value went by flashing
    deltaThrown: false,           // the change thrown up from the field, +1
    rangeBar: false,              // a bar along the foot: to the value, or from low to high
    demo: 'off',                  // off | count | wander: in Preview only, never in a plug-in
  },

  // A Text input's motion (utils/textInputMotion.js; the Components showcase's Text input), drawn round the
  // field in Preview and the player, never sent: only a commit sends, and the Demo commits nothing.
  TextInput: {
    _type: 'TextInput',
    focusRing: false,             // a ring round the field while it has focus
    focusLine: false,             // a line drawn on under it while it has focus
    floatLabel: false,            // its name (the placeholder) floated above it while there are words in it
    keyFlash: false,              // the field's edge flashing at each key
    letterCount: false,           // the count of letters in it
    commitFlash: false,           // the field flashing as a commit lands
    demo: 'off',                  // off | type | words: in Preview only, never in a plug-in
    demoWords: '',                // the Demo's words, comma-separated; '' = a few patch names
  },

  // A Combobox's motion (utils/comboboxMotion.js; the Components showcase's Combobox), drawn over the box
  // and on its list in Preview and the player, never sent. What its words do as the choice changes is
  // the text engine's and needs nothing here.
  Combobox: {
    _type: 'Combobox',
    arrowTurn: false,             // the arrow turned over while the list is open
    listDrop: false,              // the list dropping open, its rows one after another
    highlightGlide: false,        // the highlight gliding from row to row
    pickFlash: false,             // the box flashing as a choice lands
    optionDots: false,            // a dot for each option along the foot, the chosen lit
    optionCount: false,           // the choice's place counted, 3/8
    demo: 'off',                  // off | step | jump: in Preview only, never in a plug-in
  },

  // A Label's motion (utils/labelMotion.js; the Components showcase's Label), drawn over its words in
  // Preview and the player, never sent: a Label sends nothing. The text engine's effects are its other
  // presets and need nothing here.
  Label: {
    _type: 'Label',
    inkUnderline: false,          // an underline drawn on as the words arrive and change
    marker: false,                // a highlighter stroke swept on behind them
    caret: false,                 // a caret blinking after the last letter
    marquee: false,               // words too long for the label scrolled across and back
    demo: 'off',                  // off | words | type: in Preview only, never in a plug-in
    demoWords: '',                // the Demo's words after the label's own, comma-separated; '' = ours
    markerColour: 'FFFFD54A',
  },

  Panic: {
    _type: 'Panic',
    label: 'PANIC',
    scope: 'all',                 // all (16 channels) | channel
    channel: 1,                   // when scope = 'channel'
    resetControllers: true,       // also send CC 121, for a stuck mod wheel
    centreBend: true,             // also recentre pitch bend
    clearLocal: true,             // silence this panel's own note controls too
    showSummary: true,            // the second line saying what it will do
    editable: true,
    // Colours.
    faceColour: 'FF2A1416',
    borderColour: 'FFE05C5C',
    labelColour: 'FFF2C94C',
    flashColour: 'FFE05C5C',
    // MOTION (utils/panicMotion.js; the Components showcase's Panic). Drawn in Preview and the player only,
    // never on the canvas and never sent. Alarm: hazard stripes, a beacon, the channels it reaches.
    hazard: false,
    beacon: false,
    scopeTicks: false,
    // Fire: a shockwave, the channels lit in turn, a tick and "sent".
    shockwave: false,
    channelSweep: false,
    sentTick: false,
    // A fire drill in Preview: off | drill. Drawn only, never sent, never in an exported plug-in; a real
    // press takes it over.
    demo: 'off',
  },

  /** Transport — the master clock. Everything time-based used to run on its own
   *  steps-per-second and could not lock to anything; this is what they sync to.
   *  Emits MIDI clock rather than driving a parameter, so no DeviceBindings. */
  Transport: {
    _type: 'Transport',
    bpm: 120,
    swing: 0,                    // shuffle for every synced step follower
    source: 'internal',           // internal | external (follow MIDI clock in)
    beatsPerBar: 4,
    beatUnit: 4,
    runOnLoad: false,
    // Loop points — a bar range the position folds into. Master clock only:
    // following a DAW or an incoming clock, the other end owns the position.
    loopEnabled: false,
    loopStartBar: 1,             // 1-based, as musicians count
    loopLengthBars: 4,
    countInBars: 0,              // bars of silence before the first step (0 = off)             // start the clock as soon as the panel opens
    clockOut: false,              // send MIDI clock — 24 messages per quarter note
    // Which device the clock, start, stop and song-position go to. Empty means "work it out":
    // if the panel names exactly one device, that is the one. Clock used to be sent to a
    // hardcoded `mainSynth`, so a panel whose controls named anything else — the GAIA names
    // itself — had its transport messages dropped with nothing said.
    clockDevice: '',
    editable: true,               // press play / tap tempo in preview
    showPosition: true,           // the bar.beat.tick readout
    showTap: true,                // the tap-tempo button
    // Colours.
    faceColour: 'FF141420',
    accentColour: 'FF39D98A',
    beatColour: 'FFF2C94C',
    labelColour: 'FFB9B9B9',
    // MOTION (utils/transportMotion.js; the Components showcase's Transport). Drawn in Preview and the
    // player only, never on the canvas, and never anything the clock does. The beat: the face flashing,
    // a lamp per beat of the bar, a metronome's needle, a ring from the play button as a bar begins.
    beatFlash: false,
    beatLamps: false,
    pendulum: false,
    downbeatRing: false,
    // The position: the bar rolling over, a line through the bar, where it is in its loop, the count-in
    // thrown up.
    barOdometer: false,
    barProgress: false,
    loopSweep: false,
    countInThrown: false,
    // The tempo pulsing on the beat; the off-beats drawn as late as the swing plays them.
    tempoPulse: false,
    swingLean: false,
    // A clock drawn running by itself in Preview: off | run | countin. Never the real clock, never in an
    // exported plug-in; Play runs the real one in its place.
    demo: 'off',
  },

  /** Constraint — linked parameters that always preserve a relationship the synth
   *  can't express (sum=100% / ordered / ratio / mirror); each is a fan-out port. */
  Constraint: {
    _type: 'Constraint',
    mode: 'sum',                  // sum | order | ratio | mirror | free
    minGap: 0,                    // order mode: minimum gap between members
    editable: true,              // drag the member bars in preview
    showValues: true,
    showBadge: true,             // the rule badge (Σ=100% / a≤b≤c / …)
    // Members: the linked parameters. Each is a bindable "Member" port.
    members: [
      { id: 'c0', label: 'Osc 1', value: 0.5, colour: 'FF39D98A' },
      { id: 'c1', label: 'Osc 2', value: 0.3, colour: 'FF5B9BD5' },
      { id: 'c2', label: 'Noise', value: 0.2, colour: 'FF9B8AFF' },
    ],
    // Colours.
    fieldColour: 'FF0E0E13',
    trackColour: '18FFFFFF',
    linkColour: '55F2C94C',
    labelColour: 'FFB9B9B9',
    // MOTION (utils/constraintMotion.js; the Components showcase's Constraint). Drawn in Preview and the
    // player only, never on the canvas and never sent. Rule: arrows on the bars pushed, a sum stacked,
    // light along the chain, the badge flashing.
    pushArrows: false,
    sumStack: false,
    chainPulse: false,
    badgeFlash: false,
    // Bars: ghosts of the heights before a move, the driven bar glowing, the deltas.
    ghosts: false,
    driverGlow: false,
    deltas: false,
    // The bars dragged by themselves in Preview: off | drag | cycle. Drawn only, never sent, never in an
    // exported plug-in; a hand on a bar takes it over.
    demo: 'off',
  },

  /** Kinetic — a physics "bouncing ball": gravity + wall-bounce + drag drive a
   *  ball in a box; emits x / y / speed / bounce as modulation (fan-out). */
  Kinetic: {
    _type: 'Kinetic',
    running: true,               // integrate the physics in preview / player
    syncToTransport: false,      // advance in musical time (freezes when stopped)
    gravity: 0,                   // downward pull (0 = zero-g billiard)
    restitution: 0.92,           // wall bounce energy kept (1 = perpetual)
    friction: 0.04,              // air drag per second
    keepAlive: 0.35,             // re-kick strength when the ball nearly stalls
    editable: true,              // fling the ball in preview
    showTrail: true,
    showWalls: true,
    // Starting position + velocity.
    initial: { x: 0.5, y: 0.72, vx: 0.7, vy: 0.2 },
    // Colours.
    fieldColour: 'FF0D0D12',
    ballColour: 'FF39D98A',
    trailColour: '6639D98A',
    wallColour: '332A6BA8',
    labelColour: 'FFB9B9B9',
    // MOTION (utils/kineticMotion.js; the Components showcase's Kinetic). Drawn in Preview and the player
    // only, never on the canvas and never sent. Ball: squashed and stretched, hotter the faster, ghosts,
    // an arrow for its velocity.
    squash: false,
    speedGlow: false,
    ghosts: false,
    velocityArrow: false,
    // Walls: the wall it hits flashing, a ring from the impact, the bounces counted.
    wallFlash: false,
    impactRing: false,
    bounceCount: false,
    // Output: lines to the edges where x and y are read, a speed meter, a lamp for the bounce gate.
    crosshair: false,
    speedMeter: false,
    gateLamp: false,
    // A ball of its own moved in Preview: off | fling | tilt. Drawn only, never sent, never in an
    // exported plug-in; a hand flinging the real ball takes it over.
    demo: 'off',
  },

  /** Orbit — a spatial poly-LFO: satellites orbit a centre, each emitting a live
   *  0..1 modulation value from its position (one bindable port per satellite). */
  Orbit: {
    _type: 'Orbit',
    phase: 0,                     // global clock 0..1 (advanced by the run ticker)
    running: true,               // animate in preview / player
    rate: 0.25,                  // global cycles per second (free-running)
    syncToTransport: false,      // time the global cycle off the Transport
    cycleBars: 4,                // global cycle length in bars, when synced
    editable: true,              // allow dragging satellites in preview
    showTrails: true,            // comet trails behind satellites
    showSpokes: true,            // spoke from centre to each satellite
    showRings: true,             // faint orbit rings
    showValues: false,           // per-satellite value readout
    // Satellites: each sits at radius (0..1) + base angle (deg), orbits at `ratio`
    // turns per global cycle (sign = direction), and emits a live value from its
    // position via `output` (y | x | sine | radius), scaled by depth, optionally
    // inverted. Each is a bindable port ("Node N").
    nodes: [
      { id: 'n0', label: 'Node 1', radius: 0.85, angle: 90, ratio: 1, output: 'y', depth: 1, invert: false, enabled: true, colour: 'FF39D98A' },
      { id: 'n1', label: 'Node 2', radius: 0.55, angle: 210, ratio: -2, output: 'x', depth: 0.7, invert: false, enabled: true, colour: 'FF5B9BD5' },
      { id: 'n2', label: 'Node 3', radius: 0.35, angle: 330, ratio: 3, output: 'sine', depth: 1, invert: true, enabled: true, colour: 'FFF2994A' },
    ],
    // Colours.
    fieldColour: 'FF0D0D12',
    ringColour: '332A6BA8',
    centreColour: 'FF3A3A44',
    labelColour: 'FFB9B9B9',
    // MOTION (utils/orbitMotion.js; the Components showcase's Orbit). Drawn in Preview and the player
    // only, never on the canvas and never sent. Paths: each ring lit behind its satellite, a ring flashing
    // as its satellite comes round, the hub pulsing each cycle, ticks round the edge as satellites pass.
    pathArc: false,
    lapFlash: false,
    hubPulse: false,
    edgeTicks: false,
    // Output: a meter for each satellite, a spark at the top of its swing, its shadow, a scope.
    meters: false,
    peakSpark: false,
    shadow: false,
    scope: false,
    // Links: lines between satellites by how close they are, a flash where two line up.
    links: false,
    lineUp: false,
    // The orbit moved by itself in Preview: off | drag | speed. Drawn only, never sent, never in an
    // exported plug-in; a hand dragging a satellite takes it over.
    demo: 'off',
  },

  /** Ribbon — a 1-D absolute-touch strip / pitch-mod wheel with return-to-rest. */
  Ribbon: {
    _type: 'Ribbon',
    value: 0.5,                   // 0..1 current / rest position
    bipolar: false,               // value port emits −1..1 (pitch bend)
    orientation: 'vertical',      // vertical | horizontal
    style: 'ribbon',              // ribbon (flat strip) | wheel (3-D wheel)
    editable: true,
    returnMode: 'none',           // none | center | min | max | rest
    returnValue: 0.5,             // rest value when returnMode = rest
    // The shared spring's vocabulary. `returnRate` (units/sec) and `returnToCenter` (a boolean)
    // were this component's own words for it before the three private springs were unified;
    // both are still READ by normalizeReturnBehavior, so an old panel keeps its feel exactly —
    // rate 4 was 250ms of constant-speed walk, which is what it converts to. New panels get
    // these. See utils/returnToRest.js.
    returnTime: 125,         // ms for the whole travel; 0 = instant snap
    returnCurve: 'linear',   // linear | exp | ease
    snap: 0,                      // value snap step (0 = continuous)
    showGlow: true,               // touch glow while held
    // It draws no text. Its caption and its value are Labels attached to it (utils/labelText.js):
    // the caption's words are `label`, which scripts set; a value Label prints `valuePrecision` places.
    valuePrecision: 2,
    label: '',
    indicatorSize: 3,
    // Colours.
    trackColour: 'FF181818',
    fillColour: 'FF5B9BD5',
    indicatorColour: 'FFFFFFFF',
    glowColour: '885B9BD5',
    wheelColour: 'FF2A2A2A',
    // Motion (utils/wheelMotion.js; docs/design/component-presets.md, The pitch and mod wheels): how
    // the wheel or strip draws what it is doing, in Preview and the player only (the readout's unit
    // and bend range everywhere, as the readout itself is), never a value sent. All off, so a wheel
    // draws as it always has. The Demo moves the drawn wheel by itself in Preview only, never in an
    // exported plug-in, until a hand takes it.
    rollRidges: false,
    settle: false,
    lift: false,
    detentTick: false,
    bendLight: false,
    fillRail: false,
    centreLamp: false,
    ledLadder: false,
    readoutUnit: 'plain',         // plain | semitones | midi
    bendRange: 2,                 // semitones either way, for the semitone readout and ticks
    throwValues: false,
    bendArc: false,
    echo: false,
    ticks: false,
    // The touch strip's own (the Components showcase's Touch strip): rings where a finger lands, its trail
    // as it slides, a glow under it. Only on the flat strip; a wheel is turned, not touched at a place.
    touchRings: false,
    fingerTrail: false,
    touchGlow: false,
    demo: 'off',                  // off | vibrato | swell | sweep | tap (the strip's)
  },

  /**
   * Numpad — type a number, commit it.
   *
   * WHAT IT IS FOR. Selecting a preset, a program, a bank slot: a value you KNOW rather than one you
   * hunt for. A knob on a 0..127 range is 128 indistinguishable positions and a combobox of 128 rows
   * is a scroll; on hardware this is a keypad, and the reason is that "call up 47" is one gesture.
   *
   * DEVICE-AGNOSTIC ON PURPOSE. It emits a NUMBER through Value, so what it means is whatever it is
   * bound to — a device parameter, a preset slot, a script. Nothing here knows about Program Change
   * or Bank Select; a profile's own preset model already says how a slot is recalled, and teaching
   * this component a second opinion about that is how the two start disagreeing.
   *
   * COMMIT IS EXPLICIT, which is the whole design. Typing 1, then 2, then 7 must not recall preset
   * 1, then 12, then 127 on the way past — three patch changes for one intended change, two of them
   * wrong, and on a real synth audible. So digits build a PENDING string and `Value.value` only
   * moves on Enter. `commitOnLength` exists for the fixed-width case (a 3-digit machine where 047 is
   * unambiguous) and is off by default.
   */
  Numpad: {
    _type: 'Numpad',
    min: 0,
    max: 127,
    digits: 3,                    // widest entry accepted; also the readout's width
    // Commit as soon as `digits` have been typed, rather than waiting for Enter. Off by default:
    // a machine numbered 1..128 cannot be entered blind at a fixed width.
    commitOnLength: false,
    // What the pad shows before anything is typed, and what Clear returns to. 'value' echoes the
    // committed value, which is what a hardware display does.
    placeholder: 'value',         // value | blank
    showDisplay: true,
    showClear: true,
    showEnter: true,
    // Offset between what is TYPED and what is emitted. A machine whose front panel calls its first
    // preset 1 while the wire calls it 0 is the common case, and getting this wrong is an off-by-one
    // on every recall.
    displayOffset: 0,
    editable: true,
    gap: 4,
    // Colours.
    keyColour: 'FF1B1B1B',
    keyDownColour: 'FF2E2E2E',
    keyLabelColour: 'FFE8E8E8',
    actionColour: 'FF243040',
    displayColour: 'FF0B0B0B',
    displayTextColour: 'FF7FD8B4',
    borderColour: 'FF000000',
    // MOTION (utils/numpadMotion.js; the Components showcase's Numpad). Drawn in Preview and the player
    // only, never on the canvas and never sent. Keys: a flash, a ring, the digit flying to the readout.
    pressFlash: false,
    keyRipple: false,
    digitFlight: false,
    // Display: a cursor while typing, a flash on Enter (a shake when refused), the value rolling in, a
    // bar of where it sits in its range.
    cursor: false,
    commitFlash: false,
    valueRoll: false,
    rangeBar: false,
    // Typing by itself in Preview: off | type | mistype. Drawn only, never sent, never in an exported
    // plug-in; a key pressed takes it over.
    demo: 'off',
  },

  /** Crossfader — a 1-D A/B blend with a curve law + centre detent. */
  Crossfader: {
    _type: 'Crossfader',
    mix: 0.5,                     // 0 = full A, 1 = full B
    law: 'equalPower',            // linear | equalPower | sharp
    bipolar: false,               // mix port emits −1..1 (vs 0..1)
    orientation: 'horizontal',    // horizontal | vertical
    editable: true,
    detent: 0.03,                 // centre detent snap threshold (0 = off)
    // The shared spring's vocabulary. `returnRate` (units/sec) and `returnToCenter` (a boolean)
    // were this component's own words for it before the three private springs were unified;
    // both are still READ by normalizeReturnBehavior, so an old panel keeps its feel exactly —
    // rate 4 was 250ms of constant-speed walk, which is what it converts to. New panels get
    // these. See utils/returnToRest.js.
    returnMode: 'none',      // none | center | min | max | rest — an end is now reachable
    returnValue: 0.5,
    returnTime: 250,
    returnCurve: 'linear',
    // The words its two ends are named by. It draws none: Labels attached to it show them
    // (utils/labelShows.js 'start' and 'end'), and scripts set them (labelA, labelB).
    labelA: 'A',
    labelB: 'B',
    showGains: false,             // draw per-side gain bars
    handleSize: 14,
    handleStyle: 'default',
    trackSize: 10,
    // Colours.
    trackColour: 'FF1B1B1B',
    fillAColour: 'FF5B9BD5',
    fillBColour: 'FFF2994A',
    handleColour: 'FFF2F2F2',
    detentColour: '55FFFFFF',
    // MOTION (utils/crossfaderMotion.js; the Components showcase's Crossfader). Drawn in Preview and the
    // player only, never on the canvas and never sent. The handle: rising under the hand, a tick of
    // light snapping into the centre detent, a shudder arriving at its spring's rest, ghosts of where it
    // just was.
    lift: false,
    detentSnap: false,
    settle: false,
    scratchTrail: false,
    // The blend: each end lit by its gain, a wash in the two sides' colours, a flash at an end as the
    // handle reaches it.
    sideGlow: false,
    blendWash: false,
    cutFlash: false,
    // Words: the blend said off | percent | decibels, and a side's name thrown up at its end.
    readout: 'off',
    sideThrown: false,
    // The handle moved by itself in Preview: off | sweep | cuts | drift. Drawn only, never sent, never
    // in an exported plug-in; a hand takes it over.
    demo: 'off',
  },

  /** Joystick — an XY vector pad: a puck blending four corners + X/Y axes. */
  Joystick: {
    _type: 'Joystick',
    x: 0.5,                       // normalized 0..1 puck position (y=0 bottom)
    y: 0.5,
    bipolar: true,                // X/Y ports emit −1..1 (vs 0..1)
    editable: true,
    // Spring return-to-rest on release.
    // The shared spring's vocabulary. `returnRate` (units/sec) and `returnToCenter` (a boolean)
    // were this component's own words for it before the three private springs were unified;
    // both are still READ by normalizeReturnBehavior, so an old panel keeps its feel exactly —
    // rate 4 was 250ms of constant-speed walk, which is what it converts to. New panels get
    // these. See utils/returnToRest.js.
    returnMode: 'none',      // none | center | min | max | rest — a corner is now reachable
    returnValue: 0.5,
    returnAxes: 'both',      // both | x | y — the one genuinely 2-D question, kept
    returnTime: 250,
    returnCurve: 'linear',
    // Display.
    showGrid: true,
    gridDiv: 4,
    showCrosshair: true,
    showCorners: true,
    cornerLabels: ['A', 'B', 'C', 'D'],   // TL, TR, BL, BR
    showTrail: false,
    trailLength: 24,
    puckRadius: 9,
    // Colours.
    padColour: 'FF141414',
    gridColour: '18FFFFFF',
    crosshairColour: '40FFFFFF',
    puckColour: 'FF5B9BD5',
    trailColour: '665B9BD5',
    cornerColour: 'FFF2C94C',
    labelColour: 'FFB9B9B9',
    // Motion (utils/joystickMotion.js; the Components showcase's XY pad). Drawn only, in Preview and
    // the player, never sent; all off, so a pad that sets none draws as it always has.
    growHand: false,              // the puck grows under the hand
    touchRipple: false,           // a ring spreads from a touch
    heldGlow: false,              // the puck glows while held
    stretch: false,               // it stretches along a fast move
    settle: false,                // a small bounce as it comes to rest
    trailStyle: 'line',           // line (by points, as before) | comet | ribbon | dots | echo | ink
    litGrid: false,               // grid lines lit near the puck
    gridRipple: false,            // a ripple across the grid from a touch
    quadrantTint: false,          // the quadrant it is in, tinted
    drawOn: false,                // the pad drawn in as the panel opens
    cornerWeights: false,         // each corner's mark grown by its share of the blend
    nearestCorner: false,         // the nearest corner lit, its name thrown as it changes
    blendReadout: false,          // each corner's share in per cent
    coordinates: false,           // X and Y beside the puck
    rulers: false,                // X and Y where the crosshair meets the edges
    throwValues: false,           // X and Y thrown as the hand lets go
    axisNames: false,             // the axes named along the edges
    xName: '',                    // their names; empty: what X and Y are bound to, else X and Y
    yName: '',
    demo: 'off',                  // off | circle | figure8 | scribble: in Preview only, drawn, never sent
  },

  /** Curve — a filter's frequency response, drawn from a type, a slope, a cutoff and a resonance. */
  Curve: {
    _type: 'Curve',
    mode: 'filter',               // filter | eq | wave — one filter, an equaliser's bands, or a waveform
    filterType: 'lowpass',        // lowpass | highpass | bandpass | notch
    slope: '24',                  // dB per octave: '12' | '24'
    cutoff: 0.6,                  // 0..1 from lowestHz to highestHz, even in octaves
    resonance: 0.3,               // 0..1; at 1 the peak stands resonanceDb tall
    // The controls it follows, and that its dot moves. Empty: its own value above.
    cutoffSourceId: '',
    resonanceSourceId: '',
    typeSourceId: '',             // a selector whose choice names the type ("LP 24", "High Pass")
    // The frequency axis. No device profile says where a cutoff sits in hertz, so these are the
    // panel author's to set; the readout is as right as they are.
    lowestHz: 20,
    highestHz: 20000,
    resonanceDb: 18,
    // Equaliser mode. Each band is a shelf or a bell at a frequency (0..1 along the axis), with a
    // gain (0..1, 0.5 flat, the ends gainDb down and up) and, for a bell, a width (0 broad, 1
    // narrow). Each of the three may follow a control, as the filter's values do.
    gainDb: 18,
    bands: [
      { id: 'b0', kind: 'lowshelf', freq: 0.2, gain: 0.5, q: 0.35, freqSourceId: '', gainSourceId: '', qSourceId: '' },
      { id: 'b1', kind: 'peak', freq: 0.45, gain: 0.5, q: 0.35, freqSourceId: '', gainSourceId: '', qSourceId: '' },
      { id: 'b2', kind: 'peak', freq: 0.65, gain: 0.5, q: 0.35, freqSourceId: '', gainSourceId: '', qSourceId: '' },
      { id: 'b3', kind: 'highshelf', freq: 0.85, gain: 0.5, q: 0.35, freqSourceId: '', gainSourceId: '', qSourceId: '' },
    ],
    // Waveform mode. An oscillator's shape over a few cycles. Width is a pulse's duty and a
    // triangle's lean; the shape may follow a selector, and width and level a control each.
    waveShape: 'sine',            // sine | triangle | saw | square | pulse | noise
    waveWidth: 0.5,
    waveLevel: 1,
    waveCycles: 2,
    waveSourceId: '',
    waveWidthSourceId: '',
    waveLevelSourceId: '',
    editable: true,
    // Display.
    showGrid: true,
    showLabels: true,
    showDot: true,
    showReadout: true,
    filled: true,
    lineWidth: 2,
    dotRadius: 6,
    // Colours.
    padColour: 'FF141414',
    gridColour: '18FFFFFF',
    lineColour: 'FF5B9BD5',
    fillColour: '335B9BD5',
    dotColour: 'FFF2F2F2',
    labelColour: 'FFB9B9B9',
    // Motion (utils/curveMotion.js; the Components showcase's Curve Display). Drawn only, in Preview
    // and the player, never sent; all off, so a display that sets none draws as it always has.
    drawOn: false,                // the curve drawn on, left to right, as the panel opens
    morphMs: 0,                   // ms a new shape (a type, a slope, a waveform) is eased into; 0 jumps
    ghost: false,                 // the old shape stays faintly, then fades
    lineGlow: false,              // the line lit while the curve is changing
    growHand: false,              // the dot grows under the pointer, and more while held
    touchRipple: false,           // a ring spreads from a dot as it is taken
    dragGuides: false,            // lines from the dot in hand to both axes
    dragReadout: false,           // where the dot in hand is, beside it
    peakGlow: false,              // filter: the resonance peak lit by how tall it stands
    cutoffLine: false,            // filter: a line down from the cutoff, its hertz at the foot
    stopBand: false,              // filter: the part it cuts away is shaded
    bandLit: false,               // eq: the band in hand's own bell under the curve
    gainThrown: false,            // eq: a band's gain thrown up as it is let go
    flatTick: false,              // eq: a tick on the 0 dB line as a band crosses flat
    waveScroll: false,            // wave: the waveform runs through the display
    scanDot: false,               // wave: a dot rides along the wave
    levelBreath: false,           // wave: the shading swells as the level changes
    demo: 'off',                  // off | sweep (filter) | tour (eq) | cycle (wave): Preview only, drawn, never sent
  },

  /** Matrix — a modulation routing grid: sources (rows) × destinations (cols). */
  Matrix: {
    _type: 'Matrix',
    rows: ['LFO 1', 'LFO 2', 'Env', 'Vel'],       // sources
    cols: ['Pitch', 'Cutoff', 'Amp', 'Pan'],      // destinations
    // Row-major R×C modulation amounts (−1..1 bipolar, or 0..1). Each cell is a
    // bindable port ("Src → Dest") for the fan-out mechanism.
    amounts: [0.6, 0, 0, 0, 0, -0.45, 0, 0, 0, 0, 0.8, 0, 0, 0, 0, 0.3],
    bipolar: true,
    step: 0,                    // snap step for cell amounts (0 = continuous)
    cellStyle: 'bar',           // bar | fill | dot — how a cell shows its amount
    editable: true,             // drag cells in preview
    showLabels: true,
    showValues: false,          // print the numeric amount in each cell
    rowHeaderW: 52,             // left label column width (px)
    colHeaderH: 20,             // top label row height (px)
    // Colours.
    cellBg: 'FF161616',
    gridColour: '22FFFFFF',
    posColour: 'FF39D98A',      // positive amount
    negColour: 'FFEB5757',      // negative amount
    labelColour: 'FFB9B9B9',
    activeColour: 'FFFFFFFF',
    // MOTION (utils/matrixMotion.js; the Components showcase's Matrix). Drawn in Preview and the player
    // only, never on the canvas and never sent. Routes: a pulse along each, each cell glowing by its
    // depth, each source's name pulsing, under each destination how much reaches it.
    routePulse: false,
    cellGlow: false,
    sourcePulse: false,
    destinationSum: false,
    // Under the hand: the amount thrown up as it lets go of a cell; the cell, its row and its column lit
    // while held; a cell set from outside flashing.
    valueThrown: false,
    activeHalo: false,
    changeFlash: false,
    // The amounts moved by themselves in Preview: off | sweep | patch. Drawn only, never sent, never in
    // an exported plug-in; a hand takes it over.
    demo: 'off',
  },

  /** Envelope — a draggable breakpoint / curve editor (ADSR, MSEG, …). */
  Envelope: {
    _type: 'Envelope',
    preset: 'adsr',               // adsr | ar | ad | dahdsr | mseg | free
    // Breakpoints: normalized x (time/input) + y (level/output), each with the
    // curve shape of the segment ending at it (linear | exp | log | scurve | hold).
    points: [
      { id: 'e0', x: 0, y: 0, curve: 'linear', tension: 0 },
      { id: 'e1', x: 0.25, y: 1, curve: 'exp', tension: 0 },
      { id: 'e2', x: 0.5, y: 0.6, curve: 'exp', tension: 0 },
      { id: 'e3', x: 1, y: 0, curve: 'exp', tension: 0 },
    ],
    sustainIndex: 2,              // point that holds while a note is held (-1 = none)
    loopEnabled: false,
    loopStart: 0,                 // point index of the loop start
    loopEnd: 0,                   // point index of the loop end
    // Interaction (preview): drag nodes, double-click to add / remove.
    editable: true,
    addOnDoubleClick: true,
    snapX: 0,                     // grid snap step for x (0 = free)
    snapY: 0,                     // grid snap step for y (0 = free)
    // Axis + readout. The two names and the span are written on the plot while showAxisLabels is
    // on: off to start with, since envelopes were drawn without them before anything read these.
    showAxisLabels: false,
    xLabel: 'Time',
    yLabel: 'Level',
    timeMax: 1000,                // what x = 1 stands for, in timeUnit (readout only)
    timeUnit: 'ms',
    // A moving playhead dot at the current phase (driven live by a source).
    showPlayhead: false,
    phase: 0,                     // 0..1 static phase for the dot
    phaseSourceId: '',            // range control that drives the phase in preview
    // Style.
    showGrid: true,
    gridX: 4,
    gridY: 4,
    fillUnder: true,
    lineWidth: 2,
    nodeRadius: 4,
    lineColour: 'FF5B9BD5',
    fillColour: '335B9BD5',
    nodeColour: 'FFF2F2F2',
    gridColour: '18FFFFFF',
    sustainColour: 'FFF2C94C',
    playheadColour: 'FFFFFFFF',
    // Motion (utils/envelopeMotion.js; the Components showcase's Envelope). Drawn only, never sent;
    // off, every one, so an envelope draws as it always did.
    playOn: 'off',                // off | notes: the playhead runs itself on the panel's notes and MIDI in
    demo: false,                  // in Preview only: notes of its own, so it runs with nothing plugged in
    holdMode: 'sustain',          // sustain | loop: what a held note does at the sustain point
    legato: false,                // a note while another is held carries on rather than starting again
    trace: 'dot',                 // dot | comet | glow: how the playhead looks
    levelLines: false,            // guides from the playhead to both axes, its level beside them
    sweepFill: false,             // the fill lit up to the playhead
    lightStage: false,            // the segment playing lit
    pointPulse: false,            // a point pulses as the playhead passes it
    sustainBreath: false,         // the sustain line breathes while a note is held there
    stageNames: false,            // a stage's name thrown from its point as it begins
    morphMs: 0,                   // a new shape eased into over this long (0 = at once)
    ghost: false,                 // the old shape left fading when the shape changes
    drawOn: false,                // the curve drawn on as the panel opens
    pointsIn: false,              // the points popping in one after another as the panel opens
    growHand: false,              // the point under the hand, and the one dragged, grow
    dragReadout: false,           // the dragged point's time and level beside it
    dragGuides: false,            // guides from the dragged point to both axes
  },

  /** Parts — named internal sub-elements for advanced controls. */
  Parts: {
    _type: 'Parts',
    _children: {},
  },

  /**
   * Keyboard — a piano keyboard that sends notes on click or touch.
   *
   * The key geometry is `splitZoneLayout.js`'s, unchanged: the Zone Splitter's keyboard strip
   * already knew where every white and black key goes, and a second implementation would put two
   * keyboards on one panel that disagree about where middle C is. What is here is what a splitter
   * never needed — latch, scale lock, and the octave/transpose a player reaches for.
   */
  Keyboard: {
    _type: 'Keyboard',
    lowNote: 48,                  // C3
    highNote: 72,                 // C5
    channel: 1,
    velocity: 100,
    octave: 0,                    // whole octaves added to every note sent
    transpose: 0,                 // semitones, on top of the octave
    // Latch is what makes a keyboard playable with ONE pointer: without it a chord is impossible,
    // and a chord is most of the point of having a keyboard rather than a note ribbon.
    latch: false,
    // How a note outside the panel's key is treated. `off` plays it; `quantize` moves it to the
    // nearest in-key note; `refuse` sends nothing. Out-of-key keys are shaded either way, so the
    // player can see the rule before they meet it.
    scaleLock: 'off',             // off | quantize | refuse
    followPanelKey: false,
    key: 0,
    scale: 'major',
    showLabels: true,             // C3, C4… on the C keys
    padding: 6,
    // How a key goes down and lights (utils/keyboardLayout.js keyboardLook; the Keyboard showcase).
    // Drawing only: what a key sends is untouched. The defaults draw a key as it always was.
    keyTravel: 'flat',            // flat | dip (a front lip that closes up, a shadow from behind)
    pressMs: 40,                  // how long a key takes to go down, 0-400
    releaseMs: 90,                // and to come up, 0-1200
    spring: 0,                    // how far past rest it comes back up, 0-1
    keyGlow: 0,                   // a glow of the held colour round a held key, 0-1
    colourBy: 'held',             // held | velocity | pitch
    afterglowMs: 0,               // how long a let-go key's light fades, 0-3000
    lightGuide: false,            // a lamp above each key, lit while it sounds
    // Notes shown that the keyboard did not play: what arrives on MIDI in (show only, never sent;
    // off, as a synth that echoes back would light every key twice), and a demo that plays in
    // Preview only, as a meter's test signal does, lighting keys and sending nothing.
    echo: false,
    echoChannel: 0,               // 0 = every channel
    demo: 'off',                  // off | phrase | chords
    // Colours.
    whiteColour: 'FFE8E8E8',
    blackColour: 'FF1A1A1A',
    heldColour: 'FF5B9BD5',
    outOfKeyColour: 'FF9A9A9A',
    labelColour: 'FF555555',
  },

  /**
   * StepSequencer — steps across, tracks down, a playhead walking left to right.
   *
   * SEPARATE from the Drum Pads and the Mod Matrix on purpose. All three are steps × tracks grids
   * and they answer three different questions: pads trigger, a matrix routes, and a sequencer
   * PLAYS — it owns a position in time, and nothing else here does.
   *
   * The clock is WALL-CLOCK. A sequence at 120 BPM runs at 120 BPM on its own and drifts against a
   * DAW's transport; tempo-sync needs MIDI clock in, which does not exist yet. Said here rather
   * than discovered later.
   */
  StepSequencer: {
    cellForm: 'rect',
    _type: 'StepSequencer',
    steps: 16,
    bpm: 120,
    division: '1/16',             // 1/4 | 1/8 | 1/8T | 1/16 | 1/16T | 1/32
    direction: 'forward',         // forward | reverse | pingpong | random
    gate: 60,                     // % of a step the note is held; capped under 100 so repeats retrigger
    // Off, so nothing that already exists changes speed. On, the step boundaries come from the
    // shared transport instead of `bpm` — the same field the Arp and the Phrase already carry.
    syncToTransport: false,
    running: false,
    position: 0,
    channel: 10,
    beatEvery: 4,                 // heavier grid line every N steps — 16 identical boxes are unreadable
    trackHeaderWidth: 64,
    padding: 6,
    tracks: [
      { id: 't0', label: 'Kick', note: 36, channel: 10, colour: 'FF5B9BD5', muted: false },
      { id: 't1', label: 'Snare', note: 38, channel: 10, colour: 'FFF2C94C', muted: false },
      { id: 't2', label: 'Hat', note: 42, channel: 10, colour: 'FF39D98A', muted: false },
    ],
    // Sparse: a cell is `{ on, velocity }` keyed "trackId:step", and an absent one is off. A dense
    // 64 × 16 grid would put a thousand `false`s in every panel file that carried a sequencer.
    pattern: {},
    // Colours.
    cellColour: 'FF1E1E24',
    cellOnColour: 'FF5B9BD5',
    playheadColour: '885B9BD5',
    gridColour: 'FF2E2E36',
    labelColour: 'FFB9B9B9',
    // Steps switched by hand in Preview and the player: a click toggles one, a drag paints a run
    // (as the Phrase's do). Off leaves the pattern to the editor.
    editable: true,
    // Motion (utils/stepSequencerMotion.js; docs/design/component-presets.md, The Step Sequencer):
    // how it draws what it plays, in Preview and the player only, never a note or a message. All off,
    // so a sequencer draws as it always has. The Demo walks the pattern by itself, drawn and never
    // sent, in Preview only and never in an exported plug-in.
    playheadStyle: 'column',      // column | line | ring
    glide: false,
    comet: false,
    trigger: 'none',              // none | flash | pop | ripple | decay
    rowLight: false,
    beatFlash: false,
    downbeat: false,
    cycleSweep: false,
    velocityHeight: false,
    stepCount: false,
    notesThrown: false,
    barBeat: false,
    stepPop: false,
    paintTrail: false,
    demo: false,
  },

  /**
   * MenuBar — a strip of titles, each dropping a menu (utils/menuBarModel.js).
   *
   * `rows` is the menu's own flat row list (utils/menuModel.js), one level taller: a row with no
   * parent is a title on the bar. It starts empty here and the Insert entry gives a new bar its
   * first rows, as it gives a Menu Button its two: a list in these defaults is the baseline every
   * saved bar's rows are a difference from.
   */
  MenuBar: {
    _type: 'MenuBar',
    opens: 'click',               // click | press | hover
    density: 'normal',            // compact | normal | roomy
    accent: '',
    menuWidth: 0,
    itemPadding: 10,
    gap: 2,
    align: 'left',                // left | center | right
    fontSize: 12,
    bold: false,
    fontFamily: '',               // '' = the panel's own lettering
    fontWeight: 0,                // 100 to 900 for a font with a weight axis; 0 = what Bold says
    titleStyle: 'fill',           // fill | outline | underline | pill: how the lit title is drawn
    titleRadius: 3,
    textColour: 'FFDDDDDD',
    litColour: 'FF3A5A80',
    litTextColour: 'FFFFFFFF',
    // Its motion (utils/menuBarMotion.js; the Components showcase's Menu Bar), drawn in Preview and the
    // player: a line to the title lit, a flash and a ring from a title as its menu opens, and the Demo's
    // titles lit in turn (Preview only). All off: a bar draws as it always has.
    indicator: false,
    titleFlash: false,
    titleRipple: false,
    demo: 'off',                  // off | tour
    rows: [],
  },

  /**
   * TabContainer — a container with pages and a strip to switch between them.
   *
   * `pageIndex` is a BINDABLE PORT, which is the reason this is a component rather than a Group
   * with some visibility toggles: a footswitch changing the page is a real performance gesture and
   * it needs somewhere to send its value.
   */
  TabContainer: {
    _type: 'TabContainer',
    pageIndex: 0,
    edge: 'top',                  // top | bottom | left | right
    stripSize: 26,
    showStrip: true,
    pages: [
      { id: 'p0', label: 'Page 1' },
      { id: 'p1', label: 'Page 2' },
    ],
    // Colours.
    appearance: 'flat',
    accentColour: 'FFE2A52C',
    stripColour: 'FF1B1B20',
    tabColour: 'FF26262E',
    activeTabColour: 'FF3A5A80',
    labelColour: 'FFB9B9B9',
    activeLabelColour: 'FFFFFFFF',
    // Its motion (utils/tabMotion.js; the Components showcase's Tab container), drawn in Preview and the
    // player. Strip: a bar sliding to the tab showing, the new tab flashing, a ring from it. Page: sliding in,
    // fading in, its name thrown, a dot per page. The Demo (Tour) pages through it in Preview only, drawn.
    indicator: false,
    tabFlash: false,
    tabRipple: false,
    pageSlide: false,
    pageFade: false,
    nameThrown: false,
    pageDots: false,
    demo: 'off',
  },

  /**
   * ScrollArea — a clipping container with a scrollbar for oversized content.
   *
   * The scroll extent is measured from the CHILDREN, never set by the author. An author-set extent
   * goes stale the moment a control moves, and then the scrollbar either stops short of a control
   * that is really there or scrolls past the end into nothing — both of which look like the scroll
   * area is broken rather than like the number is.
   */
  ScrollArea: {
    _type: 'ScrollArea',
    direction: 'vertical',        // vertical | horizontal | both
    scrollMode: 'line',           // line (a notch is a stated distance) | smooth (raw delta)
    lineHeight: 24,
    scrollbarSize: 10,
    scrollX: 0,
    scrollY: 0,
    // Colours.
    trackColour: 'FF1A1A1A',
    thumbColour: 'FF454550',
    // Its motion (utils/scrollMotion.js; the Components showcase's Scroll area), drawn in Preview and the
    // player. Content: gliding, springing back past an end, fading at an edge with more past it. Bar: the
    // thumb lit while it scrolls, how far in the corner, a chevron saying there is more. The Demo (Browse,
    // Drift) moves the content in Preview only, drawn; the accent is the light's, the chevron's.
    accentColour: 'FF5B9BD5',
    glide: false,
    bounce: false,
    edgeFade: false,
    thumbGlow: false,
    readout: false,
    hint: false,
    demo: 'off',
  },

  /**
   * Shape — a vector primitive drawn as a real path.
   *
   * The Background section can already be a rectangle, and with a big enough corner radius a
   * stadium. What it cannot be is an ellipse at an arbitrary aspect ratio, a line at an angle, or a
   * polygon — and those are the shapes somebody wants when they say "shape". Hence a path, hence a
   * renderer, hence this section.
   */
  Shape: {
    _type: 'Shape',
    // rectangle | ellipse | line, plus every polygon in shapeGeometry.js — triangle, diamond,
    // pentagon, hexagon, star, chevron, arrow, plus and the rest. Read from there rather than
    // listed again here, so the placeable Shape and the designer's draw tools cannot drift.
    kind: 'rectangle',
    cornerRadius: 0,         // rectangle only
    // A line runs corner to corner of the box by default, so dragging the box IS drawing the line —
    // an angle field on top of that would give two ways to say the same thing and let them disagree.
    lineCap: 'butt',         // butt | round | square
    rotation: 0,
    fillEnabled: true,
    fillColour: 'FF2A2A32',
    strokeEnabled: true,
    strokeColour: 'FF3A3A44',
    strokeWidth: 1,
    strokeStyle: 'solid',    // solid | dashed | dotted
    strokeDash: 6,
    // Its motion (utils/shapeMotion.js; the Components showcase's Shape), drawn in Preview and the player.
    drawOn: false,           // the outline drawn on as the panel opens
    dashMarch: false,        // dashes marching round the outline
    trace: false,            // a bright trace running along the outline
    spin: false,             // turning slowly about its centre
    ripple: false,           // rings of its outline spreading from it
    glow: false,             // a glow breathing about it
    demo: 'off',             // off | morph: in Preview only, never in a plug-in
  },

  /** Bindings — value-driven mappings into root or part properties. */
  Bindings: {
    _type: 'Bindings',
    enabled: true,
    debug: false,
    _children: {},
  },

  /** DeviceBindings — component ports bound to semantic device parameters. */
  DeviceBindings: {
    _type: 'DeviceBindings',
    enabled: true,
    debug: false,
    bindings: [],
  },

  /** States — contains named state override children. Starts empty. */
  States: {
    _type: 'States',
    enabled: true,
    debug: false,
      priority: ['hover', 'focused', 'checked', 'mixed', 'dragging', 'pressed', 'disabled'],
    _children: {},
  },

  /** Scripts — portable command graph scripts per event trigger. Starts empty. */
  Scripts: {
    _type: 'Scripts',
    enabled: true,
    runInPreview: true,
    scripts: [],
  },

  /** Animations — named animation definitions. Starts empty. */
  Animations: {
    _type: 'Animations',
    enabled: true,
    // Read by nothing; the Animation tab's "just fired" lights are how you watch an animation now.
    // It stays because removing a schema field is not free here: serialization strips values equal
    // to this default, so every saved `debug: false` would start being written out, and a custom
    // component's package fingerprint covers the section, so every package would re-fingerprint.
    debug: false,
    _children: {},
  },

  /** Designer — authoring metadata for custom component workshop controls. */
  Designer: {
    _type: 'Designer',
    version: 1,
    mode: 'workshop',
    authoringStage: 'foundation',
    selectedAssistantContext: 'overview',
    selectedLayer: '',
    selectedValueChannel: '',
    selectedBehavior: '',
    selectedHitZone: '',
    selectedGenerator: '',
    selectedAsset: '',
    activeVariant: 'default',
    preview: {
      state: 'base',
      animationsEnabled: true,
      showHitZones: false,
      showBounds: true,
      showValues: true,
      testValue: 0.5,
    },
    notes: '',
  },

  /** Assets — packaged resources for custom components. */
  Assets: {
    _type: 'Assets',
    images: {},
    filmstrips: {},
    fonts: {},
    thumbnails: {},
    packagePolicy: {
      embedAssets: true,
      warnMissingFonts: true,
    },
  },

  /** ValueChannels — named internal/public values for custom components. */
  ValueChannels: {
    _type: 'ValueChannels',
    _children: {},
  },

  /** Behaviors — named behavior modules for custom components. */
  Behaviors: {
    _type: 'Behaviors',
    _children: {},
  },

  /** HitZones — independent interactive surfaces for custom components. */
  HitZones: {
    _type: 'HitZones',
    _children: {},
  },

  /** Generators — rules that create repeated/structured layers and zones. */
  Generators: {
    _type: 'Generators',
    _children: {},
  },

  /** Links — internal/external logic links between values and behaviors. */
  Links: {
    _type: 'Links',
    enabled: true,
    debug: false,
    _children: {},
  },

  /** PublishedProperties — public component API shown in normal panel editing. */
  PublishedProperties: {
    _type: 'PublishedProperties',
    inputs: {},
    outputs: {},
    editableProperties: {},
  },

  /** ExternalAPI — first-class link contract for other panel components. */
  ExternalAPI: {
    _type: 'ExternalAPI',
    version: 1,
    addressableName: '',
    acceptsExternalLinks: true,
    emitsExternalLinks: true,
    linkPolicy: 'publishedOnly',
    inputs: [],
    outputs: [],
    events: [],
  },

  /** Variants — reusable layout/style modes for custom components. */
  Variants: {
    _type: 'Variants',
    active: 'default',
    _children: {},
  },
};
