import { native } from "ziran";
import type { Resource } from "ziran";
import { open as openCallbacks, run as runCallbacks } from "./callbacks.c";

/*
 * Typed TypeScript access to the love module. Lua programs use the global
 * `love` table; TypeScript programs open the same table, assign callbacks
 * and call run(). Both call the same C natives.
 */

/** What every LÖVE object offers. */
export interface LoveObject {
  release: () => boolean;
  type: () => string;
  typeOf: (name: string) => boolean;
}

export type Drawable = Texture | ParticleSystem | Text | SpriteBatch | Mesh | Video;
/** Colors and the strings they apply to, in turn. */
export type ColoredText = (string | number[])[];
export type VertexFormat = [name: string, type: string, components: number][];

export interface ImageSettings {
  dpiscale?: number;
  linear?: boolean;
  mipmaps?: boolean;
}

export interface CanvasSettings {
  type?: TextureType;
  format?: string;
  readable?: boolean;
  msaa?: number;
  dpiscale?: number;
  mipmaps?: MipmapMode;
}

export interface FileInfo {
  type?: FileType;
  size?: number;
  modtime?: number;
}

export interface GraphicsStats {
  drawcalls?: number;
  canvasswitches?: number;
  texturememory?: number;
  images?: number;
  canvases?: number;
  fonts?: number;
  shaderswitches?: number;
  drawcallsbatched?: number;
}

export interface WindowSettings {
  fullscreen?: boolean;
  fullscreentype?: FullscreenType;
  vsync?: boolean | number;
  msaa?: number;
  stencil?: boolean;
  depth?: number;
  resizable?: boolean;
  borderless?: boolean;
  centered?: boolean;
  display?: number;
  minwidth?: number;
  minheight?: number;
  highdpi?: boolean;
  x?: number;
  y?: number;
  usedpiscale?: boolean;
  srgb?: boolean;
}

/** Canvases to draw to, with optional depth and stencil buffers. */
export type CanvasSetup = Record<string | number, unknown> | (Canvas | unknown[])[];

export type AlignMode = "center" | "left" | "right" | "justify";
export type ArcType = "pie" | "open" | "closed";
export type AreaSpreadDistribution =
  "uniform" | "normal" | "ellipse" | "borderellipse" | "borderrectangle" | "none";
export type BlendAlphaMode = "alphamultiply" | "premultiplied";
export type BlendMode =
  | "alpha"
  | "replace"
  | "screen"
  | "add"
  | "subtract"
  | "multiply"
  | "lighten"
  | "darken"
  | "additive"
  | "subtractive"
  | "multiplicative"
  | "premultiplied";
export type BufferMode = "none" | "line" | "full";
export type DisplayOrientation =
  "unknown" | "landscape" | "landscapeflipped" | "portrait" | "portraitflipped";
export type DrawMode = "fill" | "line";
export type FileMode = "r" | "w" | "a" | "c";
export type FileType = "file" | "directory" | "symlink" | "other";
export type FilterMode = "linear" | "nearest";
export type FullscreenType = "desktop" | "exclusive" | "normal";
export type GamepadAxis =
  "leftx" | "lefty" | "rightx" | "righty" | "triggerleft" | "triggerright";
export type GamepadButton =
  | "a"
  | "b"
  | "x"
  | "y"
  | "back"
  | "guide"
  | "start"
  | "leftstick"
  | "rightstick"
  | "leftshoulder"
  | "rightshoulder"
  | "dpup"
  | "dpdown"
  | "dpleft"
  | "dpright";
export type JoystickHat = "c" | "d" | "l" | "ld" | "lu" | "r" | "rd" | "ru" | "u";
export type JoystickInputType = "axis" | "button" | "hat";
export type LineJoin = "miter" | "none" | "bevel";
export type LineStyle = "rough" | "smooth";
export type MatrixLayout = "row" | "column";
export type MessageBoxType = "info" | "warning" | "error";
export type MipmapMode = "none" | "auto" | "manual";
export type ParticleInsertMode = "top" | "bottom" | "random";
export type SpriteBatchUsage = "dynamic" | "static" | "stream";
export type StackType = "transform" | "all";
export type TextureType = "2d" | "array" | "cube" | "volume";
export type VertexAttributeStep = "pervertex" | "perinstance";
export type WrapMode = "clamp" | "repeat" | "mirroredrepeat" | "clampzero";

export interface Data extends LoveObject {
  clone: () => Data;
  getSize: () => number;
  getString: () => string;
  getPointer: () => unknown;
  getFFIPointer: () => undefined;
  release: () => boolean;
}

export type Compression = "deflate" | "zlib" | "gzip" | "lz4";
export type Container = "data" | "string";
export type HintingMode = "normal" | "light" | "mono" | "none";

export interface ByteData extends Data {
  clone: () => ByteData;
}

export interface FileData extends Data {
  getFilename: () => string;
  getExtension: () => string;
  clone: () => FileData;
}

export interface CompressedData extends Data {
  getFormat: () => Compression;
  clone: () => CompressedData;
}

export interface ImageData extends Data {
  getWidth: () => number;
  getHeight: () => number;
  getFormat: () => string;
  setPixel: (x: number, y: number, r: number, g: number, b: number, a?: number) => void;
  encode: (format: "png" | "jpg" | "tga" | "bmp", filename?: string) => FileData;
  clone: () => ImageData;
  getDimensions: () => [number, number];
  getPixel: (x: number, y: number) => [number, number, number, number];
  mapPixel: (
    pixelFunction: (
      x: number,
      y: number,
      r: number,
      g: number,
      b: number,
      a: number
    ) => number[],
    x?: number,
    y?: number,
    width?: number,
    height?: number
  ) => void;
  paste: (
    source: ImageData,
    dx: number,
    dy: number,
    sx: number,
    sy: number,
    sw: number,
    sh: number
  ) => void;
}

export interface CompressedImageData extends Data {
  getWidth: (level?: number) => number;
  getHeight: (level?: number) => number;
  getFormat: () => string;
  getMipmapCount: () => number;
  getSize: () => number;
  clone: () => CompressedImageData;
  getDimensions: (level?: number) => [number, number];
}

export const image = {
  newImageData: native("love.image.newImageData") as (
    source: number | string | FileData,
    height?: number,
    format?: string,
    pixels?: string | Data
  ) => ImageData,
  isCompressed: native("love.image.isCompressed") as (path: string) => boolean,
  newCompressedData: native("love.image.newCompressedData") as (
    path: string
  ) => CompressedImageData
};

export interface Image extends Texture {
  isCompressed: () => boolean;
  getWidth: (level?: number) => number;
  getHeight: (level?: number) => number;
  isFormatLinear: () => boolean;
  replacePixels: (
    data: ImageData,
    slice?: number,
    mipmap?: number,
    x?: number,
    y?: number,
    reloadmipmaps?: boolean
  ) => void;
}

export interface Cursor extends LoveObject {
  getType: () => string;
}

export interface ParticleSystem extends LoveObject {
  clone: () => ParticleSystem;
  getCount: () => number;
  getBufferSize: () => number;
  setBufferSize: (capacity: number) => void;
  getTexture: () => Image;
  setTexture: (texture: Image) => void;
  setPosition: (x: number, y: number) => void;
  moveTo: (x: number, y: number) => void;
  setOffset: (x: number, y: number) => void;
  setEmissionRate: (perSecond: number) => void;
  setEmitterLifetime: (seconds: number) => void;
  setParticleLifetime: (min: number, max?: number) => void;
  setSpeed: (min: number, max?: number) => void;
  setDirection: (radians: number) => void;
  setSpread: (radians: number) => void;
  setLinearAcceleration: (x: number, y: number, maxX?: number, maxY?: number) => void;
  setColors: (...rgba: number[]) => void;
  setSizes: (...sizes: number[]) => void;
  setQuads: (...quads: Quad[]) => void;
  emit: (count: number) => void;
  update: (seconds: number) => void;
  start: () => void;
  pause: () => void;
  stop: () => void;
  reset: () => void;
  isActive: () => boolean;
  isPaused: () => boolean;
  isStopped: () => boolean;
  getColors: () => [
    number,
    number,
    number,
    number,
    number,
    number,
    number,
    number,
    number,
    number,
    number,
    number
  ];
  getDirection: () => number;
  getEmissionArea: () => [AreaSpreadDistribution, number, number, number, boolean];
  getEmissionRate: () => number;
  getEmitterLifetime: () => number;
  getInsertMode: () => ParticleInsertMode;
  getLinearAcceleration: () => [number, number, number, number];
  getLinearDamping: () => [number, number];
  getOffset: () => [number, number];
  getParticleLifetime: () => [number, number];
  getPosition: () => [number, number];
  getQuads: () => Quad[];
  getRadialAcceleration: () => [number, number];
  getRotation: () => [number, number];
  getSizeVariation: () => number;
  getSizes: () => [number, number, number];
  getSpeed: () => [number, number];
  getSpin: () => [number, number, number];
  getSpinVariation: () => number;
  getSpread: () => number;
  getTangentialAcceleration: () => [number, number];
  hasRelativeRotation: () => boolean;
  setEmissionArea: (
    distribution: AreaSpreadDistribution,
    dx: number,
    dy: number,
    angle?: number,
    directionRelativeToCenter?: boolean
  ) => void;
  setInsertMode: (mode: ParticleInsertMode) => void;
  setLinearDamping: (min: number, max?: number) => void;
  setRadialAcceleration: (min: number, max?: number) => void;
  setRelativeRotation: (enable: boolean) => void;
  setRotation: (min: number, max?: number) => void;
  setSizeVariation: (variation: number) => void;
  setSpin: (min: number, max?: number) => void;
  setSpinVariation: (variation: number) => void;
  setTangentialAcceleration: (min: number, max?: number) => void;
}

export interface Font extends LoveObject {
  setFallbacks: (...fonts: Font[]) => void;
  getAscent: () => number;
  getDescent: () => number;
  getBaseline: () => number;
  getDPIScale: () => number;
  getKerning: (left: string | number, right: string | number) => number;
  setFilter: (min: FilterMode, mag: FilterMode, anisotropy?: number) => void;
  hasGlyphs: (...glyphs: (string | number)[]) => boolean;
  getLineHeight: () => number;
  setLineHeight: (factor: number) => void;
  getWidth: (text: string) => number;
  getHeight: () => number;
  getFilter: () => [FilterMode, FilterMode, number];
  getWrap: {
    (text: string, wraplimit: number): [number, string[]];
    (coloredtext: ColoredText, wraplimit: number): [number, string[]];
  };
}

export interface Quad extends LoveObject {
  setViewport: (
    x: number,
    y: number,
    w: number,
    h: number,
    sw?: number,
    sh?: number
  ) => void;
  getTextureDimensions: () => [number, number];
  getViewport: () => [number, number, number, number];
}

export interface Random {
  random: (low?: number, high?: number) => number;
  setSeed: (low: number, high?: number) => void;
  getState: () => string;
  setState: (state: string) => void;
}

/** What `conf` can change before the window opens. */
export interface Configuration {
  identity?: string;
  exclusiveSave: boolean;
  version: string;
  console: boolean;
  window: {
    title: string;
    width: number;
    height: number;
    minwidth: number;
    minheight: number;
    resizable: boolean;
    fullscreen: boolean;
    borderless: boolean;
    vsync: number;
    msaa: number;
  };
  modules: Record<string, boolean>;
}

export interface Love {
  conf?: (configuration: Configuration) => void;
  /** Replaces the main loop; the returned function runs once per frame. */
  run?: () => (() => number | string | undefined) | void;
  load?: () => void;
  update?: (dt: number) => void;
  draw?: () => void;
  keypressed?: (key: string, scancode: string, repeat: boolean) => void;
  keyreleased?: (key: string, scancode: string) => void;
  textinput?: (text: string) => void;
  mousepressed?: (
    x: number,
    y: number,
    button: number,
    istouch: boolean,
    presses: number
  ) => void;
  mousereleased?: (
    x: number,
    y: number,
    button: number,
    istouch: boolean,
    presses: number
  ) => void;
  mousemoved?: (x: number, y: number, dx: number, dy: number, istouch: boolean) => void;
  wheelmoved?: (x: number, y: number) => void;
  resize?: (width: number, height: number) => void;
  focus?: (focused: boolean) => void;
  mousefocus?: (inside: boolean) => void;
  quit?: () => boolean | void;
  directorydropped?: (path: string) => void;
  displayrotated?: (index: number, orientation: DisplayOrientation) => void;
  errorhandler?: (msg: string) => (() => unknown) | void;
  filedropped?: (file: DroppedFile) => void;
  gamepadaxis?: (joystick: Joystick, axis: GamepadAxis, value: number) => void;
  gamepadpressed?: (joystick: Joystick, button: GamepadButton) => void;
  gamepadreleased?: (joystick: Joystick, button: GamepadButton) => void;
  joystickadded?: (joystick: Joystick) => void;
  joystickaxis?: (joystick: Joystick, axis: number, value: number) => void;
  joystickhat?: (joystick: Joystick, hat: number, direction: JoystickHat) => void;
  joystickpressed?: (joystick: Joystick, button: number) => void;
  joystickreleased?: (joystick: Joystick, button: number) => void;
  joystickremoved?: (joystick: Joystick) => void;
  lowmemory?: () => void;
  textedited?: (text: string, start: number, length: number) => void;
  threaderror?: (thread: Thread, errorstr: string) => void;
  touchmoved?: (
    id: string,
    x: number,
    y: number,
    dx: number,
    dy: number,
    pressure: number
  ) => void;
  touchpressed?: (
    id: string,
    x: number,
    y: number,
    dx: number,
    dy: number,
    pressure: number
  ) => void;
  touchreleased?: (
    id: string,
    x: number,
    y: number,
    dx: number,
    dy: number,
    pressure: number
  ) => void;
  visible?: (visible: boolean) => void;
}

export const open: () => Love = openCallbacks;
export const run: () => void = runCallbacks;
export const getVersion = native("love.getVersion") as () => [
  number,
  number,
  number,
  string
];
export const isVersionCompatible = native("love.isVersionCompatible") as {
  (version: string): boolean;
  (major: number, minor: number, revision?: number): boolean;
};
export const hasDeprecationOutput = native(
  "love.hasDeprecationOutput"
) as () => boolean;
export const setDeprecationOutput = native("love.setDeprecationOutput") as (
  enable: boolean
) => void;

export interface GlyphData extends Data {
  clone: () => GlyphData;
  getGlyph: () => number;
  getGlyphString: () => string;
  getAdvance: () => number;
  getWidth: () => number;
  getHeight: () => number;
  getFormat: () => string;
  getSize: () => number;
  getString: () => string;
  getBearing: () => [number, number];
  getBoundingBox: () => [number, number, number, number];
  getDimensions: () => [number, number];
}

export interface Rasterizer extends LoveObject {
  getGlyphData: (code: string | number) => GlyphData;
  getGlyphCount: () => number;
  getAdvance: () => number;
  getAscent: () => number;
  getDescent: () => number;
  getHeight: () => number;
  getLineHeight: () => number;
  hasGlyphs: (...glyphs: (string | number)[]) => boolean;
}

export const font = {
  newImageRasterizer: native("love.font.newImageRasterizer") as (
    image: ImageData | FileData | string,
    glyphs: string,
    spacing?: number,
    scale?: number
  ) => Rasterizer,
  newBMFontRasterizer: native("love.font.newBMFontRasterizer") as (
    descriptor: string | FileData,
    images?: ImageData | ImageData[],
    scale?: number
  ) => Rasterizer,
  newRasterizer: native("love.font.newRasterizer") as (
    source?: string | Resource | number,
    sizeOrHint?: number | HintingMode,
    hintOrScale?: HintingMode | number,
    scale?: number
  ) => Rasterizer,
  newTrueTypeRasterizer: native("love.font.newTrueTypeRasterizer") as (
    source?: string | Resource | number,
    sizeOrHint?: number | HintingMode,
    hintOrScale?: HintingMode | number,
    scale?: number
  ) => Rasterizer,
  newGlyphData: native("love.font.newGlyphData") as (
    raster: Rasterizer,
    code: string | number
  ) => GlyphData,
  newFont: native("love.font.newFont") as {
    (size?: number, hinting?: HintingMode, dpiscale?: number): Font;
    (
      source: string | Resource | FileData | Rasterizer,
      size?: number | string,
      hinting?: HintingMode,
      dpiscale?: number
    ): Font;
  }
};

export interface Text extends LoveObject {
  add: {
    (
      textstring: string,
      x?: number,
      y?: number,
      angle?: number,
      sx?: number,
      sy?: number,
      ox?: number,
      oy?: number,
      kx?: number,
      ky?: number
    ): number;
    (
      coloredtext: ColoredText,
      x?: number,
      y?: number,
      angle?: number,
      sx?: number,
      sy?: number,
      ox?: number,
      oy?: number,
      kx?: number,
      ky?: number
    ): number;
  };
  addf: {
    (
      textstring: string,
      wraplimit: number,
      align: AlignMode,
      x: number,
      y: number,
      angle?: number,
      sx?: number,
      sy?: number,
      ox?: number,
      oy?: number,
      kx?: number,
      ky?: number
    ): number;
    (
      coloredtext: ColoredText,
      wraplimit: number,
      align: AlignMode,
      x: number,
      y: number,
      angle?: number,
      sx?: number,
      sy?: number,
      ox?: number,
      oy?: number,
      kx?: number,
      ky?: number
    ): number;
  };
  set: (text: string) => void;
  setf: (text: string, limit: number, align: string) => void;
  clear: () => void;
  getFont: () => Font;
  setFont: (font: Font) => void;
  getWidth: (index?: number) => number;
  getHeight: (index?: number) => number;
  getDimensions: (index?: number) => [number, number];
}

export interface SpriteBatch extends LoveObject {
  add: {
    (
      x: number,
      y: number,
      r?: number,
      sx?: number,
      sy?: number,
      ox?: number,
      oy?: number,
      kx?: number,
      ky?: number
    ): number;
    (
      quad: Quad,
      x: number,
      y: number,
      r?: number,
      sx?: number,
      sy?: number,
      ox?: number,
      oy?: number,
      kx?: number,
      ky?: number
    ): number;
  };
  set: {
    (
      spriteindex: number,
      x: number,
      y: number,
      r?: number,
      sx?: number,
      sy?: number,
      ox?: number,
      oy?: number,
      kx?: number,
      ky?: number
    ): void;
    (
      spriteindex: number,
      quad: Quad,
      x: number,
      y: number,
      r?: number,
      sx?: number,
      sy?: number,
      ox?: number,
      oy?: number,
      kx?: number,
      ky?: number
    ): void;
  };
  clear: () => void;
  flush: () => void;
  getBufferSize: () => number;
  getCount: () => number;
  getTexture: () => Image;
  setTexture: (image: Image) => void;
  setColor: (r: number, g: number, b: number, a?: number) => void;
  setDrawRange: (start?: number, count?: number) => void;
  addLayer: {
    (
      layerindex: number,
      x?: number,
      y?: number,
      r?: number,
      sx?: number,
      sy?: number,
      ox?: number,
      oy?: number,
      kx?: number,
      ky?: number
    ): number;
    (
      layerindex: number,
      quad: Quad,
      x?: number,
      y?: number,
      r?: number,
      sx?: number,
      sy?: number,
      ox?: number,
      oy?: number,
      kx?: number,
      ky?: number
    ): number;
    (layerindex: number, transform: Transform): number;
    (layerindex: number, quad: Quad, transform: Transform): number;
  };
  attachAttribute: (name: string, mesh: Mesh) => void;
  getColor: () => [number, number, number, number];
  setLayer: {
    (
      spriteindex: number,
      layerindex: number,
      x?: number,
      y?: number,
      r?: number,
      sx?: number,
      sy?: number,
      ox?: number,
      oy?: number,
      kx?: number,
      ky?: number
    ): void;
    (
      spriteindex: number,
      layerindex: number,
      quad: Quad,
      x?: number,
      y?: number,
      r?: number,
      sx?: number,
      sy?: number,
      ox?: number,
      oy?: number,
      kx?: number,
      ky?: number
    ): void;
    (spriteindex: number, layerindex: number, transform: Transform): void;
    (spriteindex: number, layerindex: number, quad: Quad, transform: Transform): void;
  };
}

export type MeshMode = "points" | "fan" | "strip" | "triangles";

export interface Mesh extends LoveObject {
  getDrawMode: () => MeshMode;
  setDrawMode: (mode: MeshMode) => void;
  setDrawRange: (start?: number, count?: number) => void;
  getVertexCount: () => number;
  setVertex: (index: number, ...values: number[]) => void;
  setVertexAttribute: (index: number, attribute: number, ...values: number[]) => void;
  setVertexMap: (...indices: number[]) => void;
  isAttributeEnabled: (name: string) => boolean;
  setAttributeEnabled: (name: string, enabled: boolean) => void;
  setTexture: (texture?: Image) => void;
  flush: () => void;
  attachAttribute: (
    name: string,
    mesh: Mesh,
    step?: VertexAttributeStep,
    attachname?: string
  ) => void;
  detachAttribute: (name: string) => boolean;
  getDrawRange: () => [number, number];
  getTexture: () => Texture | undefined;
  getVertex: {
    (index: number): number[];
    (index: number): [number, number, number, number, number, number, number, number];
  };
  getVertexAttribute: (vertexindex: number, attributeindex: number) => number[];
  getVertexFormat: () => VertexFormat;
  getVertexMap: () => number[];
  setVertices: {
    (vertices: number[][], startvertex?: number, count?: number): void;
    (data: Data, startvertex?: number): void;
  };
}

export interface DroppedFile extends File {}

export interface File extends LoveObject {
  close: () => boolean;
  flush: () => boolean | [boolean, string];
  getBuffer: () => [BufferMode, number];
  getFilename: () => string;
  getMode: () => FileMode;
  getSize: () => number;
  isEOF: () => boolean;
  isOpen: () => boolean;
  lines: () => () => string | undefined;
  open: (mode: FileMode) => boolean | [boolean, string];
  read: {
    (bytes?: number): [string, number];
    (container: Container, bytes?: number): [FileData | string, number];
  };
  seek: (pos: number) => boolean;
  setBuffer: (mode: BufferMode, size?: number) => boolean | [boolean, string];
  tell: () => number;
  write: {
    (data: string, size?: number): boolean | [boolean, string];
    (data: Data, size?: number): boolean | [boolean, string];
  };
}

export interface Canvas extends Texture {
  generateMipmaps: () => void;
  getMSAA: () => number;
  getMipmapMode: () => MipmapMode;
  newImageData: {
    (): ImageData;
    (
      slice: number,
      mipmap: number,
      x: number,
      y: number,
      width: number,
      height: number
    ): ImageData;
  };
  renderTo: (func: () => void, ...rest: unknown[]) => void;
}

export interface Texture extends LoveObject {
  getDPIScale: () => number;
  getDepth: () => number;
  getDepthSampleMode: () => CompareMode | undefined;
  getDimensions: () => [number, number];
  getFilter: () => [FilterMode, FilterMode, number];
  getFormat: () => string;
  getHeight: () => number;
  getLayerCount: () => number;
  getMipmapCount: () => number;
  getMipmapFilter: () => [FilterMode, number];
  getPixelDimensions: () => [number, number];
  getPixelHeight: () => number;
  getPixelWidth: () => number;
  getTextureType: () => TextureType;
  getWidth: () => number;
  getWrap: () => [WrapMode, WrapMode, WrapMode];
  isReadable: () => boolean;
  setDepthSampleMode: (compare?: CompareMode) => void;
  setFilter: (min: FilterMode, mag?: FilterMode, anisotropy?: number) => void;
  setMipmapFilter: (filtermode?: FilterMode, sharpness?: number) => void;
  setWrap: (horiz: WrapMode, vert?: WrapMode, depth?: WrapMode) => void;
}

export interface BezierCurve extends LoveObject {
  evaluate: (t: number) => [number, number];
  getControlPoint: (i: number) => [number, number];
  getControlPointCount: () => number;
  getDegree: () => number;
  getDerivative: () => BezierCurve;
  getSegment: (startpoint: number, endpoint: number) => BezierCurve;
  insertControlPoint: (x: number, y: number, i?: number) => void;
  removeControlPoint: (index: number) => void;
  render: (depth?: number) => number[];
  renderSegment: (startpoint: number, endpoint: number, depth?: number) => number[];
  rotate: (angle: number, ox?: number, oy?: number) => void;
  scale: (s: number, ox?: number, oy?: number) => void;
  setControlPoint: (i: number, x: number, y: number) => void;
  translate: (dx: number, dy: number) => void;
}

export interface RandomGenerator extends LoveObject {
  getSeed: () => [number, number];
  getState: () => string;
  random: (min?: number, max?: number) => number;
  randomNormal: (stddev?: number, mean?: number) => number;
  setSeed: (low: number, high?: number) => void;
  setState: (state: string) => void;
}

export interface Transform extends LoveObject {
  apply: (other: Transform) => Transform;
  clone: () => Transform;
  getMatrix: () => [
    number,
    number,
    number,
    number,
    number,
    number,
    number,
    number,
    number,
    number,
    number,
    number,
    number,
    number,
    number,
    number
  ];
  inverse: () => Transform;
  inverseTransformPoint: (localX: number, localY: number) => [number, number];
  isAffine2DTransform: () => boolean;
  reset: () => Transform;
  rotate: (angle: number) => Transform;
  scale: (sx: number, sy?: number) => Transform;
  setMatrix: {
    (
      e1_1: number,
      e1_2: number,
      e1_3: number,
      e1_4: number,
      e2_1: number,
      e2_2: number,
      e2_3: number,
      e2_4: number,
      e3_1: number,
      e3_2: number,
      e3_3: number,
      e3_4: number,
      e4_1: number,
      e4_2: number,
      e4_3: number,
      e4_4: number
    ): Transform;
    (
      layout: MatrixLayout,
      e1_1: number,
      e1_2: number,
      e1_3: number,
      e1_4: number,
      e2_1: number,
      e2_2: number,
      e2_3: number,
      e2_4: number,
      e3_1: number,
      e3_2: number,
      e3_3: number,
      e3_4: number,
      e4_1: number,
      e4_2: number,
      e4_3: number,
      e4_4: number
    ): Transform;
    (layout: MatrixLayout, matrix: number[] | number[][]): Transform;
  };
  setTransformation: (
    x: number,
    y: number,
    angle?: number,
    sx?: number,
    sy?: number,
    ox?: number,
    oy?: number,
    kx?: number,
    ky?: number
  ) => Transform;
  shear: (kx: number, ky: number) => Transform;
  transformPoint: (globalX: number, globalY: number) => [number, number];
  translate: (dx: number, dy: number) => Transform;
}

export interface ChainShape extends Shape {
  getChildEdge: (index: number) => EdgeShape;
  getNextVertex: () => [number, number];
  getPoint: (index: number) => [number, number];
  getPoints: () => [number, number, number, number];
  getPreviousVertex: () => [number, number];
  getVertexCount: () => number;
  setNextVertex: (x: number, y: number) => void;
  setPreviousVertex: (x: number, y: number) => void;
}

export interface CircleShape extends Shape {
  getPoint: () => [number, number];
  getRadius: () => number;
  setPoint: (x: number, y: number) => void;
  setRadius: (radius: number) => void;
}

export interface Contact extends LoveObject {
  getChildren: () => [number, number];
  getFixtures: () => [Fixture, Fixture];
  getFriction: () => number;
  getNormal: () => [number, number];
  getPositions: () => [number, number, number, number];
  getRestitution: () => number;
  isEnabled: () => boolean;
  isTouching: () => boolean;
  resetFriction: () => void;
  resetRestitution: () => void;
  setEnabled: (enabled: boolean) => void;
  setFriction: (friction: number) => void;
  setRestitution: (restitution: number) => void;
}

export interface DistanceJoint extends Joint {
  getDampingRatio: () => number;
  getFrequency: () => number;
  getLength: () => number;
  setDampingRatio: (ratio: number) => void;
  setFrequency: (Hz: number) => void;
  setLength: (l: number) => void;
}

export interface EdgeShape extends Shape {
  getNextVertex: () => [number, number];
  getPoints: () => [number, number, number, number];
  getPreviousVertex: () => [number, number];
  setNextVertex: (x: number, y: number) => void;
  setPreviousVertex: (x: number, y: number) => void;
}

export interface FrictionJoint extends Joint {
  getMaxForce: () => number;
  getMaxTorque: () => number;
  setMaxForce: (maxForce: number) => void;
  setMaxTorque: (torque: number) => void;
}

export interface GearJoint extends Joint {
  getJoints: () => [Joint, Joint];
  getRatio: () => number;
  setRatio: (ratio: number) => void;
}

export interface MotorJoint extends Joint {
  getAngularOffset: () => number;
  getLinearOffset: () => [number, number];
  setAngularOffset: (angleoffset: number) => void;
  setLinearOffset: (x: number, y: number) => void;
}

export interface MouseJoint extends Joint {
  getDampingRatio: () => number;
  getFrequency: () => number;
  getMaxForce: () => number;
  getTarget: () => [number, number];
  setDampingRatio: (ratio: number) => void;
  setFrequency: (freq: number) => void;
  setMaxForce: (f: number) => void;
  setTarget: (x: number, y: number) => void;
}

export interface PolygonShape extends Shape {
  getPoints: () => [number, number, number, number];
}

export interface PrismaticJoint extends Joint {
  areLimitsEnabled: () => boolean;
  getAxis: () => [number, number];
  getJointSpeed: () => number;
  getJointTranslation: () => number;
  getLimits: () => [number, number];
  getLowerLimit: () => number;
  getMaxMotorForce: () => number;
  getMotorForce: (invdt: number) => number;
  getMotorSpeed: () => number;
  getReferenceAngle: () => number;
  getUpperLimit: () => number;
  isMotorEnabled: () => boolean;
  setLimits: (lower: number, upper: number) => void;
  setLimitsEnabled: () => boolean;
  setLowerLimit: (lower: number) => void;
  setMaxMotorForce: (f: number) => void;
  setMotorEnabled: (enable: boolean) => void;
  setMotorSpeed: (s: number) => void;
  setUpperLimit: (upper: number) => void;
}

export interface PulleyJoint extends Joint {
  getConstant: () => number;
  getGroundAnchors: () => [number, number, number, number];
  getLengthA: () => number;
  getLengthB: () => number;
  getMaxLengths: () => [number, number];
  getRatio: () => number;
  setConstant: (length: number) => void;
  setMaxLengths: (max1: number, max2: number) => void;
  setRatio: (ratio: number) => void;
}

export interface RevoluteJoint extends Joint {
  areLimitsEnabled: () => boolean;
  getJointAngle: () => number;
  getJointSpeed: () => number;
  getLimits: () => [number, number];
  getLowerLimit: () => number;
  getMaxMotorTorque: () => number;
  getMotorSpeed: () => number;
  getMotorTorque: () => number;
  getReferenceAngle: () => number;
  getUpperLimit: () => number;
  hasLimitsEnabled: () => boolean;
  isMotorEnabled: () => boolean;
  setLimits: (lower: number, upper: number) => void;
  setLimitsEnabled: (enable: boolean) => void;
  setLowerLimit: (lower: number) => void;
  setMaxMotorTorque: (f: number) => void;
  setMotorEnabled: (enable: boolean) => void;
  setMotorSpeed: (s: number) => void;
  setUpperLimit: (upper: number) => void;
}

export interface RopeJoint extends Joint {
  getMaxLength: () => number;
  setMaxLength: (maxLength: number) => void;
}

export interface WeldJoint extends Joint {
  getDampingRatio: () => number;
  getFrequency: () => number;
  getReferenceAngle: () => number;
  setDampingRatio: (ratio: number) => void;
  setFrequency: (freq: number) => void;
}

export interface WheelJoint extends Joint {
  getAxis: () => [number, number];
  getJointSpeed: () => number;
  getJointTranslation: () => number;
  getMaxMotorTorque: () => number;
  getMotorSpeed: () => number;
  getMotorTorque: (invdt: number) => number;
  getSpringDampingRatio: () => number;
  getSpringFrequency: () => number;
  isMotorEnabled: () => boolean;
  setMaxMotorTorque: (maxTorque: number) => void;
  setMotorEnabled: (enable: boolean) => void;
  setMotorSpeed: (speed: number) => void;
  setSpringDampingRatio: (ratio: number) => void;
  setSpringFrequency: (freq: number) => void;
}

export type CompareMode =
  "always" | "never" | "equal" | "notequal" | "less" | "lequal" | "greater" | "gequal";
export const graphics = {
  newImageFont: native("love.graphics.newImageFont") as (
    image: ImageData | FileData | string,
    glyphs: string,
    spacing?: number,
    scale?: number
  ) => Font,
  newVideo: native("love.graphics.newVideo") as (
    source: string | VideoStream,
    options?: { audio?: boolean }
  ) => Video,
  newShader: native("love.graphics.newShader") as (
    code: string,
    vertex?: string
  ) => Shader,
  setShader: native("love.graphics.setShader") as (shader?: Shader) => void,
  getShader: native("love.graphics.getShader") as () => Shader | undefined,
  newArrayImage: native("love.graphics.newArrayImage") as (
    slices: (string | ImageData | CompressedImageData | FileData)[],
    settings?: ImageSettings
  ) => Image,
  newCubeImage: native("love.graphics.newCubeImage") as {
    (filename: string, settings?: ImageSettings): Image;
    (
      faces: (string | ImageData | CompressedImageData | FileData)[],
      settings?: ImageSettings
    ): Image;
  },
  newVolumeImage: native("love.graphics.newVolumeImage") as (
    layers: (string | ImageData | CompressedImageData | FileData)[],
    settings?: ImageSettings
  ) => Image,
  captureScreenshot: native("love.graphics.captureScreenshot") as (
    target: string | Channel | ((pixels: ImageData) => void)
  ) => void,
  newMesh: native("love.graphics.newMesh") as {
    (vertices: number[][], mode?: MeshMode, usage?: SpriteBatchUsage): Mesh;
    (vertexcount: number, mode?: MeshMode, usage?: SpriteBatchUsage): Mesh;
    (
      vertexformat: VertexFormat,
      vertices: number[][],
      mode?: MeshMode,
      usage?: SpriteBatchUsage
    ): Mesh;
    (
      vertexformat: VertexFormat,
      vertexcount: number,
      mode?: MeshMode,
      usage?: SpriteBatchUsage
    ): Mesh;
    (vertexcount: number, texture?: Texture, mode?: MeshMode): Mesh;
  },
  newText: native("love.graphics.newText") as (font: Font, text?: string) => Text,
  newSpriteBatch: native("love.graphics.newSpriteBatch") as (
    image: Image,
    size?: number,
    usage?: "static" | "stream" | "dynamic"
  ) => SpriteBatch,
  setDepthMode: native("love.graphics.setDepthMode") as (
    mode?: CompareMode,
    write?: boolean
  ) => void,
  setMeshCullMode: native("love.graphics.setMeshCullMode") as (
    mode: "none" | "back" | "front"
  ) => void,
  getMeshCullMode: native("love.graphics.getMeshCullMode") as () => string,
  setFrontFaceWinding: native("love.graphics.setFrontFaceWinding") as (
    winding: "cw" | "ccw"
  ) => void,
  getFrontFaceWinding: native("love.graphics.getFrontFaceWinding") as () => string,
  setStencilTest: native("love.graphics.setStencilTest") as (
    mode?: CompareMode,
    value?: number
  ) => void,
  stencil: native("love.graphics.stencil") as (
    draw: () => void,
    action?: string,
    value?: number,
    keep?: boolean | number
  ) => void,
  present: native("love.graphics.present") as () => void,
  setColor: native("love.graphics.setColor") as {
    (r: number, g: number, b: number, a?: number): void;
    (color: number[]): void;
  },
  setBackgroundColor: native("love.graphics.setBackgroundColor") as {
    (r: number, g: number, b: number, a?: number): void;
    (color: number[]): void;
  },
  clear: native("love.graphics.clear") as {
    (): void;
    (
      r: number,
      g: number,
      b: number,
      a?: number,
      stencil?: boolean | number,
      depth?: boolean | number
    ): void;
    (color: number[], ...rest: (number[] | boolean | number)[]): void;
  },
  rectangle: native("love.graphics.rectangle") as (
    mode: DrawMode,
    x: number,
    y: number,
    width: number,
    height: number,
    rx?: number,
    ry?: number,
    segments?: number
  ) => void,
  circle: native("love.graphics.circle") as (
    mode: DrawMode,
    x: number,
    y: number,
    radius: number,
    segments?: number
  ) => void,
  line: native("love.graphics.line") as {
    (x1: number, y1: number, x2: number, y2: number, ...rest: number[]): void;
    (points: number[]): void;
  },
  print: native("love.graphics.print") as {
    (
      text: string | number | ColoredText,
      x?: number,
      y?: number,
      r?: number,
      sx?: number,
      sy?: number,
      ox?: number,
      oy?: number,
      kx?: number,
      ky?: number
    ): void;
    (text: string | number | ColoredText, transform: Transform): void;
    (text: string | number | ColoredText, font: Font, transform: Transform): void;
    (
      text: string | number | ColoredText,
      font: Font,
      x?: number,
      y?: number,
      r?: number,
      sx?: number,
      sy?: number,
      ox?: number,
      oy?: number,
      kx?: number,
      ky?: number
    ): void;
  },
  printf: native("love.graphics.printf") as {
    (
      text: string | number | ColoredText,
      x: number,
      y: number,
      limit: number,
      align?: AlignMode,
      r?: number,
      sx?: number,
      sy?: number,
      ox?: number,
      oy?: number,
      kx?: number,
      ky?: number
    ): void;
    (
      text: string | number | ColoredText,
      font: Font,
      x: number,
      y: number,
      limit: number,
      align?: AlignMode,
      r?: number,
      sx?: number,
      sy?: number,
      ox?: number,
      oy?: number,
      kx?: number,
      ky?: number
    ): void;
    (
      text: string | number | ColoredText,
      transform: Transform,
      limit: number,
      align?: AlignMode
    ): void;
    (
      text: string | number | ColoredText,
      font: Font,
      transform: Transform,
      limit: number,
      align?: AlignMode
    ): void;
  },
  newImage: native("love.graphics.newImage") as (
    source: string | Resource | FileData | CompressedImageData | ImageData,
    settings?: ImageSettings
  ) => Image,
  newQuad: native("love.graphics.newQuad") as {
    (x: number, y: number, width: number, height: number, sw: number, sh: number): Quad;
    (x: number, y: number, width: number, height: number, texture: Texture): Quad;
  },
  newFont: native("love.graphics.newFont") as {
    (size?: number, hinting?: HintingMode, dpiscale?: number): Font;
    (
      source: string | Resource | FileData | Rasterizer,
      size?: number | string,
      hinting?: HintingMode,
      dpiscale?: number
    ): Font;
  },
  setFont: native("love.graphics.setFont") as (font: Font) => void,
  newParticleSystem: native("love.graphics.newParticleSystem") as (
    texture: Image,
    capacity?: number
  ) => ParticleSystem,
  getSystemLimits: native("love.graphics.getSystemLimits") as () => Record<
    string,
    number
  >,
  setColorMask: native("love.graphics.setColorMask") as (
    red?: boolean,
    green?: boolean,
    blue?: boolean,
    alpha?: boolean
  ) => void,
  draw: native("love.graphics.draw") as {
    (
      drawable: Drawable,
      x?: number,
      y?: number,
      r?: number,
      sx?: number,
      sy?: number,
      ox?: number,
      oy?: number,
      kx?: number,
      ky?: number
    ): void;
    (
      texture: Texture,
      quad: Quad,
      x: number,
      y: number,
      r?: number,
      sx?: number,
      sy?: number,
      ox?: number,
      oy?: number,
      kx?: number,
      ky?: number
    ): void;
    (drawable: Drawable, transform: Transform): void;
    (texture: Texture, quad: Quad, transform: Transform): void;
  },
  push: native("love.graphics.push") as (stack?: StackType) => void,
  pop: native("love.graphics.pop") as () => void,
  translate: native("love.graphics.translate") as (x: number, y: number) => void,
  scale: native("love.graphics.scale") as (sx: number, sy?: number) => void,
  rotate: native("love.graphics.rotate") as (angle: number) => void,
  getWidth: native("love.graphics.getWidth") as () => number,
  getHeight: native("love.graphics.getHeight") as () => number,
  applyTransform: native("love.graphics.applyTransform") as (
    transform: Transform
  ) => void,
  arc: native("love.graphics.arc") as {
    (
      drawmode: DrawMode,
      x: number,
      y: number,
      radius: number,
      angle1: number,
      angle2: number,
      segments?: number
    ): void;
    (
      drawmode: DrawMode,
      arctype: ArcType,
      x: number,
      y: number,
      radius: number,
      angle1: number,
      angle2: number,
      segments?: number
    ): void;
  },
  discard: native("love.graphics.discard") as (
    discardcolor?: boolean | boolean[],
    discardstencil?: boolean
  ) => void,
  drawInstanced: native("love.graphics.drawInstanced") as {
    (
      mesh: Mesh,
      instancecount: number,
      x?: number,
      y?: number,
      r?: number,
      sx?: number,
      sy?: number,
      ox?: number,
      oy?: number,
      kx?: number,
      ky?: number
    ): void;
    (mesh: Mesh, instancecount: number, transform: Transform): void;
  },
  drawLayer: native("love.graphics.drawLayer") as {
    (
      texture: Texture,
      layerindex: number,
      x?: number,
      y?: number,
      r?: number,
      sx?: number,
      sy?: number,
      ox?: number,
      oy?: number,
      kx?: number,
      ky?: number
    ): void;
    (
      texture: Texture,
      layerindex: number,
      quad: Quad,
      x?: number,
      y?: number,
      r?: number,
      sx?: number,
      sy?: number,
      ox?: number,
      oy?: number,
      kx?: number,
      ky?: number
    ): void;
    (texture: Texture, layerindex: number, transform: Transform): void;
    (texture: Texture, layerindex: number, quad: Quad, transform: Transform): void;
  },
  ellipse: native("love.graphics.ellipse") as (
    mode: DrawMode,
    x: number,
    y: number,
    radiusx: number,
    radiusy: number,
    segments?: number
  ) => void,
  flushBatch: native("love.graphics.flushBatch") as () => void,
  getBackgroundColor: native("love.graphics.getBackgroundColor") as () => [
    number,
    number,
    number,
    number
  ],
  getBlendMode: native("love.graphics.getBlendMode") as () => [
    BlendMode,
    BlendAlphaMode
  ],
  getCanvas: native("love.graphics.getCanvas") as () => Canvas | undefined,
  getCanvasFormats: native("love.graphics.getCanvasFormats") as (
    readable?: boolean
  ) => Record<string, boolean>,
  getColor: native("love.graphics.getColor") as () => [number, number, number, number],
  getColorMask: native("love.graphics.getColorMask") as () => [
    boolean,
    boolean,
    boolean,
    boolean
  ],
  getDPIScale: native("love.graphics.getDPIScale") as () => number,
  getDefaultFilter: native("love.graphics.getDefaultFilter") as () => [
    FilterMode,
    FilterMode,
    number
  ],
  getDepthMode: native("love.graphics.getDepthMode") as () => [CompareMode, boolean],
  getDimensions: native("love.graphics.getDimensions") as () => [number, number],
  getFont: native("love.graphics.getFont") as () => Font,
  getImageFormats: native("love.graphics.getImageFormats") as () => Record<
    string,
    boolean
  >,
  getLineJoin: native("love.graphics.getLineJoin") as () => LineJoin,
  getLineStyle: native("love.graphics.getLineStyle") as () => LineStyle,
  getLineWidth: native("love.graphics.getLineWidth") as () => number,
  getPixelDimensions: native("love.graphics.getPixelDimensions") as () => [
    number,
    number
  ],
  getPixelHeight: native("love.graphics.getPixelHeight") as () => number,
  getPixelWidth: native("love.graphics.getPixelWidth") as () => number,
  getPointSize: native("love.graphics.getPointSize") as () => number,
  getRendererInfo: native("love.graphics.getRendererInfo") as () => [
    string,
    string,
    string,
    string
  ],
  getScissor: native("love.graphics.getScissor") as () =>
    [number, number, number, number] | undefined,
  getStackDepth: native("love.graphics.getStackDepth") as () => number,
  getStats: native("love.graphics.getStats") as (
    stats?: GraphicsStats
  ) => GraphicsStats,
  getStencilTest: native("love.graphics.getStencilTest") as () => [CompareMode, number],
  getSupported: native("love.graphics.getSupported") as () => Record<string, boolean>,
  getTextureTypes: native("love.graphics.getTextureTypes") as () => Record<
    string,
    boolean
  >,
  intersectScissor: native("love.graphics.intersectScissor") as (
    x: number,
    y: number,
    width: number,
    height: number
  ) => void,
  inverseTransformPoint: native("love.graphics.inverseTransformPoint") as (
    screenX: number,
    screenY: number
  ) => [number, number],
  isActive: native("love.graphics.isActive") as () => boolean,
  isGammaCorrect: native("love.graphics.isGammaCorrect") as () => boolean,
  isWireframe: native("love.graphics.isWireframe") as () => boolean,
  newCanvas: native("love.graphics.newCanvas") as {
    (): Canvas;
    (width: number, height: number, settings?: CanvasSettings): Canvas;
    (width: number, height: number, layers: number, settings?: CanvasSettings): Canvas;
  },
  origin: native("love.graphics.origin") as () => void,
  points: native("love.graphics.points") as {
    (x: number, y: number, ...rest: number[]): void;
    (points: number[] | number[][]): void;
  },
  polygon: native("love.graphics.polygon") as {
    (mode: DrawMode, ...vertices: number[]): void;
    (mode: DrawMode, vertices: number[]): void;
  },
  replaceTransform: native("love.graphics.replaceTransform") as (
    transform: Transform
  ) => void,
  reset: native("love.graphics.reset") as () => void,
  setBlendMode: native("love.graphics.setBlendMode") as (
    mode: BlendMode,
    alphamode?: BlendAlphaMode
  ) => void,
  setCanvas: native("love.graphics.setCanvas") as {
    (): void;
    (canvas: Canvas, sliceOrMipmap?: number, mipmap?: number): void;
    (...canvases: Canvas[]): void;
    (setup: CanvasSetup): void;
  },
  setDefaultFilter: native("love.graphics.setDefaultFilter") as (
    min: FilterMode,
    mag?: FilterMode,
    anisotropy?: number
  ) => void,
  setLineJoin: native("love.graphics.setLineJoin") as (join: LineJoin) => void,
  setLineStyle: native("love.graphics.setLineStyle") as (style: LineStyle) => void,
  setLineWidth: native("love.graphics.setLineWidth") as (width: number) => void,
  setNewFont: native("love.graphics.setNewFont") as {
    (size?: number, hinting?: HintingMode, dpiscale?: number): Font;
    (
      source: string | Resource | FileData | Rasterizer,
      size?: number | string,
      hinting?: HintingMode,
      dpiscale?: number
    ): Font;
  },
  setPointSize: native("love.graphics.setPointSize") as (size: number) => void,
  setScissor: native("love.graphics.setScissor") as {
    (x: number, y: number, width: number, height: number): void;
    (): void;
  },
  setWireframe: native("love.graphics.setWireframe") as (enable: boolean) => void,
  shear: native("love.graphics.shear") as (kx: number, ky: number) => void,
  transformPoint: native("love.graphics.transformPoint") as (
    globalX: number,
    globalY: number
  ) => [number, number],
  validateShader: native("love.graphics.validateShader") as (
    gles: boolean,
    code: string,
    vertex?: string
  ) => boolean | [boolean, string]
};

export const timer = {
  getTime: native("love.timer.getTime") as () => number,
  getFPS: native("love.timer.getFPS") as () => number,
  getAverageDelta: native("love.timer.getAverageDelta") as () => number,
  getDelta: native("love.timer.getDelta") as () => number,
  sleep: native("love.timer.sleep") as (s: number) => void,
  step: native("love.timer.step") as () => number
};

export type KeyboardQuery = (
  key?: string | string[],
  ...otherKeys: string[]
) => boolean;

export const keyboard = {
  isDown: native("love.keyboard.isDown") as KeyboardQuery,
  isScancodeDown: native("love.keyboard.isScancodeDown") as KeyboardQuery,
  setKeyRepeat: native("love.keyboard.setKeyRepeat") as (enabled: boolean) => void,
  hasKeyRepeat: native("love.keyboard.hasKeyRepeat") as () => boolean,
  setTextInput: native("love.keyboard.setTextInput") as (
    enabled: boolean,
    x?: number,
    y?: number,
    width?: number,
    height?: number
  ) => void,
  hasTextInput: native("love.keyboard.hasTextInput") as () => boolean,
  hasScreenKeyboard: native("love.keyboard.hasScreenKeyboard") as () => boolean,
  showScreenKeyboard: native("love.keyboard.showScreenKeyboard") as () => void,
  hideScreenKeyboard: native("love.keyboard.hideScreenKeyboard") as () => void,
  getKeyFromScancode: native("love.keyboard.getKeyFromScancode") as (
    scancode: string
  ) => string,
  getScancodeFromKey: native("love.keyboard.getScancodeFromKey") as (
    key: string
  ) => string
};

export const mouse = {
  newCursor: native("love.mouse.newCursor") as (
    image: ImageData | string,
    x?: number,
    y?: number
  ) => Cursor,
  setX: native("love.mouse.setX") as (x: number) => void,
  setY: native("love.mouse.setY") as (y: number) => void,
  setPosition: native("love.mouse.setPosition") as (x: number, y: number) => void,
  getX: native("love.mouse.getX") as () => number,
  getY: native("love.mouse.getY") as () => number,
  isDown: native("love.mouse.isDown") as (...buttons: number[]) => boolean,
  isCursorSupported: native("love.mouse.isCursorSupported") as () => boolean,
  getSystemCursor: native("love.mouse.getSystemCursor") as (type: string) => Cursor,
  setCursor: native("love.mouse.setCursor") as (cursor?: Cursor) => void,
  getCursor: native("love.mouse.getCursor") as () => Cursor | undefined,
  setGrabbed: native("love.mouse.setGrabbed") as (grabbed: boolean) => void,
  getGrabbed: native("love.mouse.getGrabbed") as () => boolean,
  isGrabSupported: native("love.mouse.isGrabSupported") as () => boolean,
  setRelativeMode: native("love.mouse.setRelativeMode") as (relative: boolean) => void,
  getRelativeMode: native("love.mouse.getRelativeMode") as () => boolean,
  isRelativeSupported: native("love.mouse.isRelativeSupported") as () => boolean,
  getPosition: native("love.mouse.getPosition") as () => [number, number],
  isGrabbed: native("love.mouse.isGrabbed") as () => boolean,
  isVisible: native("love.mouse.isVisible") as () => boolean,
  setVisible: native("love.mouse.setVisible") as (visible: boolean) => void
};

export const math = {
  isConvex: native("love.math.isConvex") as (...points: number[]) => boolean,
  newRandom: native("love.math.newRandom") as (seed?: number) => Random,
  colorFromBytes: native("love.math.colorFromBytes") as (
    rb: number,
    gb: number,
    bb: number,
    ab?: number
  ) => [number, number, number, number],
  colorToBytes: native("love.math.colorToBytes") as (
    r: number,
    g: number,
    b: number,
    a?: number
  ) => [number, number, number, number],
  gammaToLinear: native("love.math.gammaToLinear") as {
    (r: number, g: number, b: number): [number, number, number];
    (color: number[]): [number, number, number];
    (c: number): number;
  },
  getRandomSeed: native("love.math.getRandomSeed") as () => [number, number],
  getRandomState: native("love.math.getRandomState") as () => string,
  linearToGamma: native("love.math.linearToGamma") as {
    (lr: number, lg: number, lb: number): [number, number, number];
    (color: number[]): [number, number, number];
    (lc: number): number;
  },
  newBezierCurve: native("love.math.newBezierCurve") as {
    (vertices: number[]): BezierCurve;
    (...vertices: number[]): BezierCurve;
  },
  newRandomGenerator: native("love.math.newRandomGenerator") as (
    low?: number,
    high?: number
  ) => RandomGenerator,
  newTransform: native("love.math.newTransform") as {
    (): Transform;
    (
      x: number,
      y: number,
      angle?: number,
      sx?: number,
      sy?: number,
      ox?: number,
      oy?: number,
      kx?: number,
      ky?: number
    ): Transform;
  },
  noise: native("love.math.noise") as (
    x: number,
    y?: number,
    z?: number,
    w?: number
  ) => number,
  random: native("love.math.random") as (min?: number, max?: number) => number,
  randomNormal: native("love.math.randomNormal") as (
    stddev?: number,
    mean?: number
  ) => number,
  setRandomSeed: native("love.math.setRandomSeed") as (
    low: number,
    high?: number
  ) => void,
  setRandomState: native("love.math.setRandomState") as (state: string) => void,
  triangulate: native("love.math.triangulate") as {
    (polygon: number[]): number[][];
    (...polygon: number[]): number[][];
  }
};

export const filesystem = {
  newFileData: native("love.filesystem.newFileData") as (
    source: string | Data,
    name?: string
  ) => FileData,
  mount: native("love.filesystem.mount") as {
    (archive: string, mountpoint: string, appendToPath?: boolean): boolean;
    (filedata: FileData, mountpoint: string, appendToPath?: boolean): boolean;
    (
      data: Data,
      archivename: string,
      mountpoint: string,
      appendToPath?: boolean
    ): boolean;
  },
  unmount: native("love.filesystem.unmount") as (archive: FileData | string) => boolean,
  getRequirePath: native("love.filesystem.getRequirePath") as () => string,
  setRequirePath: native("love.filesystem.setRequirePath") as (path: string) => void,
  getCRequirePath: native("love.filesystem.getCRequirePath") as () => string,
  setCRequirePath: native("love.filesystem.setCRequirePath") as (path: string) => void,
  setSource: native("love.filesystem.setSource") as (path: string) => boolean,
  areSymlinksEnabled: native("love.filesystem.areSymlinksEnabled") as () => boolean,
  setSymlinksEnabled: native("love.filesystem.setSymlinksEnabled") as (
    enabled: boolean
  ) => void,
  load: native("love.filesystem.load") as (file: string) => () => unknown,
  /** True only after the save directory is proven durable. */
  flush: native("love.filesystem.flush") as () => boolean,
  /** True once reads can trust persisted storage (always on desktops). */
  isReady: native("love.filesystem.isReady") as () => boolean,
  /** True when ready and the record is absent; false while not ready. */
  isMissing: native("love.filesystem.isMissing") as (path: string) => boolean,
  append: native("love.filesystem.append") as {
    (name: string, data: string, size?: number): boolean | [boolean, string];
    (name: string, data: Data, size?: number): boolean | [boolean, string];
  },
  createDirectory: native("love.filesystem.createDirectory") as (
    name: string
  ) => boolean,
  getAppdataDirectory: native("love.filesystem.getAppdataDirectory") as () => string,
  getDirectoryItems: native("love.filesystem.getDirectoryItems") as (
    dir: string,
    callback?: (file: string) => void
  ) => string[],
  getIdentity: native("love.filesystem.getIdentity") as () => string,
  getInfo: native("love.filesystem.getInfo") as {
    (path: string, filtertype?: FileType, info?: FileInfo): FileInfo | undefined;
    (path: string, info: FileInfo): FileInfo | undefined;
  },
  getRealDirectory: native("love.filesystem.getRealDirectory") as (
    filepath: string
  ) => string,
  getSaveDirectory: native("love.filesystem.getSaveDirectory") as () => string,
  getSource: native("love.filesystem.getSource") as () => string,
  getSourceBaseDirectory: native(
    "love.filesystem.getSourceBaseDirectory"
  ) as () => string,
  getUserDirectory: native("love.filesystem.getUserDirectory") as () => string,
  getWorkingDirectory: native("love.filesystem.getWorkingDirectory") as () => string,
  init: native("love.filesystem.init") as (appname: string) => void,
  isFused: native("love.filesystem.isFused") as () => boolean,
  lines: native("love.filesystem.lines") as (name: string) => () => string | undefined,
  newFile: native("love.filesystem.newFile") as {
    (filename: string): File;
    (filename: string, mode: FileMode): File | [undefined, string];
  },
  read: native("love.filesystem.read") as {
    (name: string, size?: number): [string, number] | [undefined, string];
    (
      container: Container,
      name: string,
      size?: number
    ): [FileData | string, number] | [undefined, string];
  },
  remove: native("love.filesystem.remove") as (name: string) => boolean,
  setIdentity: native("love.filesystem.setIdentity") as (name: string) => void,
  write: native("love.filesystem.write") as {
    (name: string, data: string, size?: number): boolean | [boolean, string];
    (name: string, data: Data, size?: number): boolean | [boolean, string];
  },
  exists: native("love.filesystem.exists") as (path: string) => boolean,
  isDirectory: native("love.filesystem.isDirectory") as (path: string) => boolean,
  isFile: native("love.filesystem.isFile") as (path: string) => boolean,
  mountFullPath: native("love.filesystem.mountFullPath") as (
    path: string,
    mountpoint: string,
    permissions?: "read" | "readwrite",
    append?: boolean
  ) => boolean,
  unmountFullPath: native("love.filesystem.unmountFullPath") as (
    path: string
  ) => boolean
};

export const event = {
  quit: native("love.event.quit") as (exitstatus?: number | "restart") => void,
  clear: native("love.event.clear") as () => void,
  poll: native("love.event.poll") as () => () => [string, ...unknown[]] | undefined,
  pump: native("love.event.pump") as () => void,
  push: native("love.event.push") as (name: string, ...args: unknown[]) => void,
  wait: native("love.event.wait") as () => [string, ...unknown[]]
};

export const window = {
  getPosition: native("love.window.getPosition") as () => [number, number, number],
  getDisplayCount: native("love.window.getDisplayCount") as () => number,
  getDisplayName: native("love.window.getDisplayName") as (index?: number) => string,
  getDisplayOrientation: native("love.window.getDisplayOrientation") as (
    index?: number
  ) => string,
  setIcon: native("love.window.setIcon") as (image: ImageData) => boolean,
  getIcon: native("love.window.getIcon") as () => ImageData | undefined,
  hasMouseFocus: native("love.window.hasMouseFocus") as () => boolean,
  isDisplaySleepEnabled: native("love.window.isDisplaySleepEnabled") as () => boolean,
  setDisplaySleepEnabled: native("love.window.setDisplaySleepEnabled") as (
    enabled: boolean
  ) => void,
  setPosition: native("love.window.setPosition") as (
    x: number,
    y: number,
    display?: number
  ) => void,
  setVSync: native("love.window.setVSync") as (interval: number) => void,
  requestAttention: native("love.window.requestAttention") as (
    continuous?: boolean
  ) => void,
  isMaximized: native("love.window.isMaximized") as () => boolean,
  isMinimized: native("love.window.isMinimized") as () => boolean,
  isVisible: native("love.window.isVisible") as () => boolean,
  minimize: native("love.window.minimize") as () => void,
  maximize: native("love.window.maximize") as () => void,
  restore: native("love.window.restore") as () => void,
  setTitle: native("love.window.setTitle") as (title: string) => void,
  setMode: native("love.window.setMode") as (
    width: number,
    height: number,
    flags?: WindowSettings
  ) => boolean,
  close: native("love.window.close") as () => void,
  fromPixels: native("love.window.fromPixels") as {
    (pixelvalue: number): number;
    (px: number, py: number): [number, number];
  },
  getDPIScale: native("love.window.getDPIScale") as () => number,
  getDesktopDimensions: native("love.window.getDesktopDimensions") as (
    displayindex?: number
  ) => [number, number],
  getFullscreen: native("love.window.getFullscreen") as () => [boolean, FullscreenType],
  getFullscreenModes: native("love.window.getFullscreenModes") as (
    displayindex?: number
  ) => { width: number; height: number }[],
  getMode: native("love.window.getMode") as () => [number, number, WindowSettings],
  getSafeArea: native("love.window.getSafeArea") as () => [
    number,
    number,
    number,
    number
  ],
  getTitle: native("love.window.getTitle") as () => string,
  getVSync: native("love.window.getVSync") as () => number,
  hasFocus: native("love.window.hasFocus") as () => boolean,
  isOpen: native("love.window.isOpen") as () => boolean,
  setFullscreen: native("love.window.setFullscreen") as (
    fullscreen: boolean,
    fstype?: FullscreenType
  ) => boolean,
  showMessageBox: native("love.window.showMessageBox") as {
    (
      title: string,
      message: string,
      type?: MessageBoxType,
      attachtowindow?: boolean
    ): boolean;
    (
      title: string,
      message: string,
      buttonlist: (string | number)[],
      type?: MessageBoxType,
      attachtowindow?: boolean
    ): number;
  },
  toPixels: native("love.window.toPixels") as {
    (value: number): number;
    (x: number, y: number): [number, number];
  },
  updateMode: native("love.window.updateMode") as (
    width: number,
    height: number,
    settings?: WindowSettings
  ) => boolean,
  getDimensions: native("love.window.getDimensions") as () => [number, number],
  getWidth: native("love.window.getWidth") as () => number,
  getHeight: native("love.window.getHeight") as () => number
};

export interface Shape extends LoveObject {
  getType: () => "circle" | "edge" | "polygon" | "chain";
  getRadius: () => number;
  getChildCount: () => number;
  testPoint: (x: number, y: number, angle: number, px: number, py: number) => boolean;
  computeAABB: (
    tx: number,
    ty: number,
    tr: number,
    childIndex?: number
  ) => [number, number, number, number];
  computeMass: (density: number) => [number, number, number, number];
  rayCast: (
    x1: number,
    y1: number,
    x2: number,
    y2: number,
    maxFraction: number,
    tx: number,
    ty: number,
    tr: number,
    childIndex?: number
  ) => [number, number, number];
}

export const joystick = {
  getJoystickCount: native("love.joystick.getJoystickCount") as () => number,
  getJoysticks: native("love.joystick.getJoysticks") as () => Joystick[],
  newVirtualJoystick: native("love.joystick.newVirtualJoystick") as (
    guid: string,
    name: string,
    axes: number,
    buttons: number,
    hats: number,
    vendor?: number,
    product?: number,
    version?: number,
    rumble?: (low: number, high: number, duration: number) => void
  ) => Joystick,
  setGamepadMapping: native("love.joystick.setGamepadMapping") as (
    guid: string,
    control: string,
    type: "axis" | "button" | "hat",
    index: number,
    direction?: string
  ) => boolean,
  getGamepadMappingString: native("love.joystick.getGamepadMappingString") as (
    guid: string
  ) => string | undefined,
  loadGamepadMappings: native("love.joystick.loadGamepadMappings") as (
    data: string
  ) => void,
  saveGamepadMappings: native("love.joystick.saveGamepadMappings") as (
    file?: string
  ) => string
};
export type BodyType = "static" | "dynamic" | "kinematic";

export interface World extends LoveObject {
  update: (
    dt: number,
    velocityiterations?: number,
    positioniterations?: number
  ) => void;
  getBodyCount: () => number;
  getJointCount: () => number;
  getContactCount: () => number;
  setGravity: (x: number, y: number) => void;
  isLocked: () => boolean;
  destroy: () => void;
  isDestroyed: () => boolean;
  getBodies: () => Body[];
  getCallbacks: () => [
    (a: Fixture, b: Fixture, contact: Contact) => void,
    (a: Fixture, b: Fixture, contact: Contact) => void,
    (a: Fixture, b: Fixture, contact: Contact) => void,
    (a: Fixture, b: Fixture, contact: Contact, ...impulses: number[]) => void
  ];
  getContactFilter: () => (a: Fixture, b: Fixture) => boolean;
  getContacts: () => Contact[];
  getGravity: () => [number, number];
  getJoints: () => Joint[];
  isSleepingAllowed: () => boolean;
  queryBoundingBox: (
    topLeftX: number,
    topLeftY: number,
    bottomRightX: number,
    bottomRightY: number,
    callback: (fixture: Fixture) => boolean
  ) => void;
  rayCast: (
    x1: number,
    y1: number,
    x2: number,
    y2: number,
    callback: (
      fixture: Fixture,
      x: number,
      y: number,
      xn: number,
      yn: number,
      fraction: number
    ) => number
  ) => void;
  setCallbacks: (
    beginContact: (a: Fixture, b: Fixture, contact: Contact) => void,
    endContact: (a: Fixture, b: Fixture, contact: Contact) => void,
    preSolve?: (a: Fixture, b: Fixture, contact: Contact) => void,
    postSolve?: (
      a: Fixture,
      b: Fixture,
      contact: Contact,
      ...impulses: number[]
    ) => void
  ) => void;
  setContactFilter: (filter: (a: Fixture, b: Fixture) => boolean) => void;
  setSleepingAllowed: (allow: boolean) => void;
  translateOrigin: (x: number, y: number) => void;
}

export interface Body extends LoveObject {
  getWorld: () => World;
  getType: () => BodyType;
  setType: (type: BodyType) => void;
  getX: () => number;
  getY: () => number;
  setPosition: (x: number, y: number) => void;
  getAngle: () => number;
  setAngle: (radians: number) => void;
  getMass: () => number;
  setMass: (mass: number) => void;
  setLinearVelocity: (x: number, y: number) => void;
  setAngularVelocity: (speed: number) => void;
  applyForce: {
    (fx: number, fy: number): void;
    (fx: number, fy: number, x: number, y: number): void;
  };
  applyLinearImpulse: {
    (ix: number, iy: number): void;
    (ix: number, iy: number, x: number, y: number): void;
  };
  destroy: () => void;
  isDestroyed: () => boolean;
  applyAngularImpulse: (impulse: number) => void;
  applyTorque: (torque: number) => void;
  getAngularDamping: () => number;
  getAngularVelocity: () => number;
  getContacts: () => Contact[];
  getFixtures: () => Fixture[];
  getGravityScale: () => number;
  getInertia: () => number;
  getJoints: () => Joint[];
  getLinearDamping: () => number;
  getLinearVelocity: () => [number, number];
  getLinearVelocityFromLocalPoint: (x: number, y: number) => [number, number];
  getLinearVelocityFromWorldPoint: (x: number, y: number) => [number, number];
  getLocalCenter: () => [number, number];
  getLocalPoint: (worldX: number, worldY: number) => [number, number];
  getLocalPoints: (
    x1: number,
    y1: number,
    x2: number,
    y2: number,
    ...rest: number[]
  ) => number[];
  getLocalVector: (worldX: number, worldY: number) => [number, number];
  getMassData: () => [number, number, number, number];
  getPosition: () => [number, number];
  getTransform: () => [number, number, number];
  getUserData: () => unknown;
  getWorldCenter: () => [number, number];
  getWorldPoint: (localX: number, localY: number) => [number, number];
  getWorldPoints: (
    x1: number,
    y1: number,
    x2: number,
    y2: number
  ) => [number, number, number, number];
  getWorldVector: (localX: number, localY: number) => [number, number];
  isActive: () => boolean;
  isAwake: () => boolean;
  isBullet: () => boolean;
  isFixedRotation: () => boolean;
  isSleepingAllowed: () => boolean;
  isTouching: (otherbody: Body) => boolean;
  resetMassData: () => void;
  setActive: (active: boolean) => void;
  setAngularDamping: (damping: number) => void;
  setAwake: (awake: boolean) => void;
  setBullet: (status: boolean) => void;
  setFixedRotation: (isFixed: boolean) => void;
  setGravityScale: (scale: number) => void;
  setInertia: (inertia: number) => void;
  setLinearDamping: (ld: number) => void;
  setMassData: (x: number, y: number, mass: number, inertia: number) => void;
  setSleepingAllowed: (allowed: boolean) => void;
  setTransform: (x: number, y: number, angle: number) => void;
  setUserData: (value: unknown) => void;
  setX: (x: number) => void;
  setY: (y: number) => void;
}

export interface Fixture extends LoveObject {
  getBody: () => Body;
  getShape: () => Shape;
  setDensity: (value: number) => void;
  setFriction: (value: number) => void;
  setRestitution: (value: number) => void;
  setSensor: (enabled: boolean) => void;
  isSensor: () => boolean;
  testPoint: (x: number, y: number) => boolean;
  destroy: () => void;
  isDestroyed: () => boolean;
  getBoundingBox: (index?: number) => [number, number, number, number];
  getCategory: () => number[];
  getDensity: () => number;
  getFilterData: () => [number, number, number];
  getFriction: () => number;
  getGroupIndex: () => number;
  getMask: () => number[];
  getMassData: () => [number, number, number, number];
  getRestitution: () => number;
  getUserData: () => unknown;
  rayCast: (
    x1: number,
    y1: number,
    x2: number,
    y2: number,
    maxFraction: number,
    childIndex?: number
  ) => [number, number, number];
  setCategory: (...rest: number[]) => void;
  setFilterData: (categories: number, mask: number, group: number) => void;
  setGroupIndex: (group: number) => void;
  setMask: (...rest: number[]) => void;
  setUserData: (value: unknown) => void;
}

export interface Joint extends LoveObject {
  getType: () => string;
  getCollideConnected: () => boolean;
  destroy: () => void;
  isDestroyed: () => boolean;
  getAnchors: () => [number, number, number, number];
  getBodies: () => [Body, Body];
  getReactionForce: (x: number) => [number, number];
  getReactionTorque: (invdt: number) => number;
  getUserData: () => unknown;
  setUserData: (value: unknown) => void;
}

export const physics = {
  newWorld: native("love.physics.newWorld") as (
    gx?: number,
    gy?: number,
    sleep?: boolean
  ) => World,
  newBody: native("love.physics.newBody") as (
    world: World,
    x?: number,
    y?: number,
    type?: BodyType
  ) => Body,
  newFixture: native("love.physics.newFixture") as (
    body: Body,
    shape: Shape,
    density?: number
  ) => Fixture,
  newDistanceJoint: native("love.physics.newDistanceJoint") as (
    a: Body,
    b: Body,
    x1: number,
    y1: number,
    x2: number,
    y2: number,
    collide?: boolean
  ) => Joint,
  newRopeJoint: native("love.physics.newRopeJoint") as (
    a: Body,
    b: Body,
    x1: number,
    y1: number,
    x2: number,
    y2: number,
    length: number,
    collide?: boolean
  ) => Joint,
  newGearJoint: native("love.physics.newGearJoint") as (
    a: Joint,
    b: Joint,
    ratio?: number,
    collide?: boolean
  ) => Joint,
  newMouseJoint: native("love.physics.newMouseJoint") as (
    body: Body,
    x: number,
    y: number
  ) => Joint,
  newMotorJoint: native("love.physics.newMotorJoint") as (
    a: Body,
    b: Body,
    factor?: number,
    collide?: boolean
  ) => Joint,
  newPulleyJoint: native("love.physics.newPulleyJoint") as (
    a: Body,
    b: Body,
    gx1: number,
    gy1: number,
    gx2: number,
    gy2: number,
    x1: number,
    y1: number,
    x2: number,
    y2: number,
    ratio: number,
    collide?: boolean
  ) => Joint,
  newFrictionJoint: native("love.physics.newFrictionJoint") as {
    (
      body1: Body,
      body2: Body,
      x: number,
      y: number,
      collideConnected?: boolean
    ): FrictionJoint;
    (
      body1: Body,
      body2: Body,
      x1: number,
      y1: number,
      x2: number,
      y2: number,
      collideConnected?: boolean
    ): FrictionJoint;
  },
  newRevoluteJoint: native("love.physics.newRevoluteJoint") as {
    (
      body1: Body,
      body2: Body,
      x: number,
      y: number,
      collideConnected?: boolean
    ): RevoluteJoint;
    (
      body1: Body,
      body2: Body,
      x1: number,
      y1: number,
      x2: number,
      y2: number,
      collideConnected?: boolean,
      referenceAngle?: number
    ): RevoluteJoint;
  },
  newWeldJoint: native("love.physics.newWeldJoint") as {
    (
      body1: Body,
      body2: Body,
      x: number,
      y: number,
      collideConnected?: boolean
    ): WeldJoint;
    (
      body1: Body,
      body2: Body,
      x1: number,
      y1: number,
      x2: number,
      y2: number,
      collideConnected?: boolean,
      referenceAngle?: number
    ): WeldJoint;
  },
  newWheelJoint: native("love.physics.newWheelJoint") as {
    (
      body1: Body,
      body2: Body,
      x: number,
      y: number,
      ax: number,
      ay: number,
      collideConnected?: boolean
    ): WheelJoint;
    (
      body1: Body,
      body2: Body,
      x1: number,
      y1: number,
      x2: number,
      y2: number,
      ax: number,
      ay: number,
      collideConnected?: boolean
    ): WheelJoint;
  },
  newPrismaticJoint: native("love.physics.newPrismaticJoint") as {
    (
      body1: Body,
      body2: Body,
      x: number,
      y: number,
      ax: number,
      ay: number,
      collideConnected?: boolean
    ): PrismaticJoint;
    (
      body1: Body,
      body2: Body,
      x1: number,
      y1: number,
      x2: number,
      y2: number,
      ax: number,
      ay: number,
      collideConnected?: boolean,
      referenceAngle?: number
    ): PrismaticJoint;
  },

  getMeter: native("love.physics.getMeter") as () => number,
  setMeter: native("love.physics.setMeter") as (pixels: number) => void,
  newCircleShape: native("love.physics.newCircleShape") as (
    radiusOrX: number,
    y?: number,
    radius?: number
  ) => Shape,
  newRectangleShape: native("love.physics.newRectangleShape") as (
    widthOrX: number,
    heightOrY: number,
    width?: number,
    height?: number,
    angle?: number
  ) => Shape,
  newPolygonShape: native("love.physics.newPolygonShape") as {
    (...vertices: number[]): Shape;
    (vertices: number[]): Shape;
  },
  newEdgeShape: native("love.physics.newEdgeShape") as (
    x1: number,
    y1: number,
    x2: number,
    y2: number
  ) => Shape,
  newChainShape: native("love.physics.newChainShape") as (
    loop: boolean,
    ...vertices: number[]
  ) => Shape,
  getDistance: native("love.physics.getDistance") as (
    fixture1: Fixture,
    fixture2: Fixture
  ) => [number, number, number, number, number]
};

export interface SoundData extends Data {
  clone: () => SoundData;
  getSampleCount: () => number;
  getSampleRate: () => number;
  getDuration: () => number;
  getBitDepth: () => number;
  getChannelCount: () => number;
  getSample: (index: number, channel?: number) => number;
  setSample: (index: number, channelOrValue: number, value?: number) => void;
}

export interface Decoder extends LoveObject {
  getSampleRate: () => number;
  getDuration: () => number;
  getBitDepth: () => number;
  getChannelCount: () => number;
  clone: () => Decoder;
  seek: (seconds: number) => void;
  decode: () => SoundData | undefined;
}

export const sound = {
  newSoundData: native("love.sound.newSoundData") as (
    source: number | string | Decoder,
    rate?: number,
    bits?: number,
    channels?: number
  ) => SoundData,
  newDecoder: native("love.sound.newDecoder") as (
    filename: string,
    bufferSize?: number
  ) => Decoder
};

export interface Source extends LoveObject {
  getPosition: () => [number, number, number];
  getVelocity: () => [number, number, number];
  getDirection: () => [number, number, number];
  getCone: () => [number, number, number, number];
  getVolumeLimits: () => [number, number];
  getAttenuationDistances: () => [number, number];
  getEffect: (name: string) => boolean | [boolean, Record<string, unknown>];
  setPitch: (pitch: number) => void;
  getPitch: () => number;
  seek: (position: number, unit?: "seconds" | "samples") => void;
  tell: (unit?: "seconds" | "samples") => number;
  queue: (buffer: SoundData, offset?: number, length?: number) => boolean;
  getFreeBufferCount: () => number;
  setFilter: (params?: Record<string, unknown>) => boolean;
  getFilter: () => Record<string, unknown> | undefined;
  setEffect: (name: string, settings?: boolean | Record<string, unknown>) => boolean;
  getActiveEffects: () => string[];
  setRelative: (enabled: boolean) => void;
  isRelative: () => boolean;
  setVolumeLimits: (min: number, max: number) => void;
  setAttenuationDistances: (ref: number, max: number) => void;
  setCone: (inner: number, outer: number, gain?: number, high?: number) => void;
  setPosition: (x: number, y: number, z: number) => void;
  setDirection: (x: number, y: number, z: number) => void;
  setVelocity: (x: number, y: number, z: number) => void;
  setAirAbsorption: (value: number) => void;
  setRolloff: (value: number) => void;
  getAirAbsorption: () => number;
  getRolloff: () => number;
  getType: () => "static" | "stream" | "queue";
  getChannelCount: () => number;
  getDuration: (unit?: "seconds" | "samples") => number;
  clone: () => Source;
  play: () => boolean;
  stop: () => void;
  pause: () => void;
  isPlaying: () => boolean;
  setVolume: (volume: number) => void;
  getVolume: () => number;
  setLooping: (looping: boolean) => void;
  isLooping: () => boolean;
}

export const audio = {
  getPosition: native("love.audio.getPosition") as () => [number, number, number],
  getVelocity: native("love.audio.getVelocity") as () => [number, number, number],
  getOrientation: native("love.audio.getOrientation") as () => [
    number,
    number,
    number,
    number,
    number,
    number
  ],
  setOrientation: native("love.audio.setOrientation") as (
    fx: number,
    fy: number,
    fz: number,
    ux: number,
    uy: number,
    uz: number
  ) => void,
  newQueueableSource: native("love.audio.newQueueableSource") as (
    rate: number,
    bits: number,
    channels: number,
    buffers?: number
  ) => Source,
  getRecordingDevices: native(
    "love.audio.getRecordingDevices"
  ) as () => RecordingDevice[],
  play: native("love.audio.play") as (...sources: Source[]) => boolean,
  /** With no arguments, returns all sources paused. Pass a list or individual sources to pause just those. */
  pause: native("love.audio.pause") as (
    first?: Source | Source[],
    ...others: Source[]
  ) => Source[] | void,
  stop: native("love.audio.stop") as (...sources: Source[]) => void,
  setDistanceModel: native("love.audio.setDistanceModel") as (model: string) => void,
  getDistanceModel: native("love.audio.getDistanceModel") as () => string,
  getActiveSourceCount: native("love.audio.getActiveSourceCount") as () => number,
  setDopplerScale: native("love.audio.setDopplerScale") as (scale: number) => void,
  getDopplerScale: native("love.audio.getDopplerScale") as () => number,
  setEffect: native("love.audio.setEffect") as (
    name: string,
    params: false | Record<string, unknown>
  ) => boolean,
  getEffect: native("love.audio.getEffect") as (
    name: string
  ) => Record<string, unknown> | undefined,
  getActiveEffects: native("love.audio.getActiveEffects") as () => string[],
  isEffectsSupported: native("love.audio.isEffectsSupported") as () => boolean,
  setMixWithSystem: native("love.audio.setMixWithSystem") as (mix: boolean) => boolean,
  getMaxSourceEffects: native("love.audio.getMaxSourceEffects") as () => number,
  getMaxSceneEffects: native("love.audio.getMaxSceneEffects") as () => number,
  setPosition: native("love.audio.setPosition") as (
    x: number,
    y: number,
    z: number
  ) => void,
  setVelocity: native("love.audio.setVelocity") as (
    x: number,
    y: number,
    z: number
  ) => void,
  newSource: native("love.audio.newSource") as (
    source: SoundData | Decoder | FileData | string,
    mode?: "static" | "stream"
  ) => Source,
  getVolume: native("love.audio.getVolume") as () => number,
  setVolume: native("love.audio.setVolume") as (volume: number) => void
};

export const data = {
  newByteData: native("love.data.newByteData") as (
    source: number | string | Data,
    offset?: number,
    size?: number
  ) => ByteData,
  newDataView: native("love.data.newDataView") as (
    source: Data,
    offset: number,
    size: number
  ) => ByteData,
  hash: native("love.data.hash") as (
    container: Container,
    algorithm: string,
    source: Data | string
  ) => ByteData | string,
  encode: native("love.data.encode") as (
    container: Container,
    format: "base64" | "hex",
    source: Data | string,
    lineLength?: number
  ) => ByteData | string,
  decode: native("love.data.decode") as (
    container: Container,
    format: "base64" | "hex",
    source: Data | string
  ) => ByteData | string,
  compress: native("love.data.compress") as (
    container: Container,
    format: Compression,
    source: Data | string,
    level?: number
  ) => CompressedData | string,
  decompress: native("love.data.decompress") as (
    container: Container,
    format: Compression | CompressedData,
    source?: Data | string
  ) => ByteData | string,
  pack: native("love.data.pack") as (
    container: Container,
    format: string,
    ...values: (number | string)[]
  ) => ByteData | string,
  unpack: native("love.data.unpack") as (
    format: string,
    data: Data | string,
    position?: number
  ) => unknown,
  getPackedSize: native("love.data.getPackedSize") as (format: string) => number
};

export interface Thread extends LoveObject {
  start: (...args: unknown[]) => boolean;
  getError: () => string | undefined;
  isRunning: () => boolean;
  wait: () => void;
}

export interface Channel extends LoveObject {
  push: (value: unknown) => number;
  hasRead: (id: number) => boolean;
  supply: (value: unknown, timeout?: number) => boolean;
  demand: (timeout?: number) => unknown;
  peek: () => unknown;
  pop: () => unknown;
  clear: () => void;
  getCount: () => number;
  performAtomic: (
    fn: (channel: Channel, ...args: unknown[]) => unknown,
    ...args: unknown[]
  ) => unknown;
}

export const thread = {
  newThread: native("love.thread.newThread") as (code: string | Data) => Thread,
  newChannel: native("love.thread.newChannel") as () => Channel,
  getChannel: native("love.thread.getChannel") as (name: string) => Channel
};

export interface Playback {
  play: () => void;
  pause: () => void;
  isPlaying: () => boolean;
  seek: (seconds: number) => void;
  tell: () => number;
  rewind: () => void;
}

export interface VideoStream extends Playback {
  getFilename: () => string;
  isPlaying: () => boolean;
  pause: () => void;
  play: () => void;
  rewind: () => void;
  seek: (offset: number) => void;
  tell: () => number;
}

export interface Video extends Playback {
  getWidth: () => number;
  getHeight: () => number;
  getStream: () => VideoStream;
  getSource: () => Source | undefined;
  setSource: (source?: Source) => void;
  setFilter: (min: FilterMode, mag: FilterMode, anisotropy?: number) => void;
  getDimensions: () => [number, number];
  getFilter: () => [FilterMode, FilterMode, number];
  isPlaying: () => boolean;
  pause: () => void;
  play: () => void;
  rewind: () => void;
  seek: (offset: number) => void;
  tell: () => number;
}

export const video = {
  newVideoStream: native("love.video.newVideoStream") as (
    filename: string
  ) => VideoStream
};

export interface Shader extends LoveObject {
  hasUniform: (name: string) => boolean;
  send: (name: string, ...values: unknown[]) => void;
  sendColor: (name: string, ...colors: number[][]) => void;
  getWarnings: () => string;
}

export interface Joystick extends LoveObject {
  getName: () => string;
  getGUID: () => string;
  getAxisCount: () => number;
  getAxis: (axis: number) => number;
  getButtonCount: () => number;
  getHatCount: () => number;
  getHat: (index: number) => string;
  isDown: (...buttons: number[]) => boolean;
  isConnected: () => boolean;
  isGamepad: () => boolean;
  getGamepadAxis: (axis: string) => number;
  isGamepadDown: (...buttons: string[]) => boolean;
  getGamepadMappingString: () => string | undefined;
  isVibrationSupported: () => boolean;
  setVibration: (low?: number, high?: number, duration?: number) => boolean;
  setVirtualInput: (
    type: "axis" | "button" | "hat",
    index: number,
    value: number | boolean | string
  ) => void;
  disconnectVirtual: () => void;
  getAxes: () => [number, number, number];
  getDeviceInfo: () => [number, number, number];
  getGamepadMapping: {
    (axis: GamepadAxis): [JoystickInputType, number, JoystickHat];
    (button: GamepadButton): [JoystickInputType, number, JoystickHat];
  };
  getID: () => [number, number];
  getVibration: () => [number, number];
}

export const system = {
  getPowerInfo: native("love.system.getPowerInfo") as (
    ueventText?: string
  ) => [
    "unknown" | "battery" | "nobattery" | "charging" | "charged",
    number | undefined,
    number | undefined
  ],
  getOS: native("love.system.getOS") as () => string,
  hasBackgroundMusic: native("love.system.hasBackgroundMusic") as () => boolean,
  openURL: native("love.system.openURL") as (url: string) => boolean,
  getClipboardText: native("love.system.getClipboardText") as () => string,
  setClipboardText: native("love.system.setClipboardText") as (text: string) => void,
  vibrate: native("love.system.vibrate") as (seconds?: number) => void,
  getProcessorCount: native("love.system.getProcessorCount") as () => number,
  getPreferredLocales: native("love.system.getPreferredLocales") as () => string[],
  getURLParameter: native("love.system.getURLParameter") as (
    name: string
  ) => string | undefined,
  hasClipboardText: native("love.system.hasClipboardText") as () => boolean
};

export const touch = {
  getTouches: native("love.touch.getTouches") as () => string[],
  getPressure: native("love.touch.getPressure") as (id: string) => number,
  getPosition: native("love.touch.getPosition") as (id: string) => [number, number],
  isDown: native("love.touch.isDown") as (...ids: string[]) => boolean
};

export interface RecordingDevice extends LoveObject {
  getName: () => string;
  getBitDepth: () => number;
  getChannelCount: () => number;
  getSampleRate: () => number;
  getSampleCount: () => number;
  isRecording: () => boolean;
  start: (samples?: number, rate?: number, bits?: number, channels?: number) => boolean;
  stop: () => SoundData | undefined;
  getData: () => SoundData | undefined;
}
