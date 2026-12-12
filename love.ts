import { native } from "ziran";
import type { Resource } from "ziran";

/*
 * Typed TypeScript access to the love module. Lua programs use the global
 * `love` table; TypeScript programs open the same table, assign callbacks
 * and call run(). Both call the same C natives.
 */

export interface CompressedImageData {
  getWidth: (level?: number) => number;
  getHeight: (level?: number) => number;
  getFormat: () => string;
  getMipmapCount: () => number;
  getSize: () => number;
  clone: () => CompressedImageData;
}

export const image = {
  isCompressed: native("love.image.isCompressed") as (path: string) => boolean,
  newCompressedData: native("love.image.newCompressedData") as (
    path: string
  ) => CompressedImageData
};

export interface Image {
  isCompressed: () => boolean;
  getFormat: () => string;
  getMipmapCount: () => number;
  getWidth: (level?: number) => number;
  getHeight: (level?: number) => number;
  setFilter: (filter: string) => void;
}

export interface Cursor {
  getType: () => "system";
}

export interface ParticleSystem {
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
}

export interface Font {
  getAscent: () => number;
  getDescent: () => number;
  getBaseline: () => number;
  getDPIScale: () => number;
  getKerning: (left: string | number, right: string | number) => number;
  setFilter: (min: string, mag?: string) => void;
  hasGlyphs: (text: string) => boolean;
  getLineHeight: () => number;
  setLineHeight: (factor: number) => void;
  getWidth: (text: string) => number;
  getHeight: () => number;
}

export interface Quad {
  setViewport: (x: number, y: number, width: number, height: number) => void;
}

export interface Random {
  random: (low?: number, high?: number) => number;
  setSeed: (low: number, high?: number) => void;
  getState: () => string;
  setState: (state: string) => void;
}

export interface Love {
  load?: () => void;
  update?: (dt: number) => void;
  draw?: () => void;
  keypressed?: (key: string, scancode: string, repeat: boolean) => void;
  keyreleased?: (key: string, scancode: string) => void;
  textinput?: (text: string) => void;
  mousepressed?: (x: number, y: number, button: number) => void;
  mousereleased?: (x: number, y: number, button: number) => void;
  mousemoved?: (x: number, y: number, dx: number, dy: number) => void;
  wheelmoved?: (x: number, y: number) => void;
  resize?: (width: number, height: number) => void;
  focus?: (focused: boolean) => void;
  mousefocus?: (inside: boolean) => void;
  quit?: () => boolean;
}

export const open: () => Love = native("love.open");
export const run: () => void = native("love.run");

export const graphics = {
  setColor: native("love.graphics.setColor") as (
    r: number,
    g: number,
    b: number,
    a?: number
  ) => void,
  setBackgroundColor: native("love.graphics.setBackgroundColor") as (
    r: number,
    g: number,
    b: number,
    a?: number
  ) => void,
  clear: native("love.graphics.clear") as () => void,
  rectangle: native("love.graphics.rectangle") as (
    mode: string,
    x: number,
    y: number,
    width: number,
    height: number,
    rx?: number,
    ry?: number
  ) => void,
  circle: native("love.graphics.circle") as (
    mode: string,
    x: number,
    y: number,
    radius: number
  ) => void,
  line: native("love.graphics.line") as (
    x1: number,
    y1: number,
    x2: number,
    y2: number
  ) => void,
  print: native("love.graphics.print") as (text: string, x: number, y: number) => void,
  printf: native("love.graphics.printf") as (
    text: string,
    x: number,
    y: number,
    limit: number,
    align?: string
  ) => void,
  newImage: native("love.graphics.newImage") as (
    source: string | Resource | CompressedImageData
  ) => Image,
  newQuad: native("love.graphics.newQuad") as (
    x: number,
    y: number,
    width: number,
    height: number,
    image: Image
  ) => Quad,
  newFont: native("love.graphics.newFont") as (
    source?: number | string | Resource,
    size?: number
  ) => Font,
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
  draw: native("love.graphics.draw") as (
    image: Image | ParticleSystem,
    x: number,
    y: number,
    rotation?: number,
    sx?: number,
    sy?: number
  ) => void,
  push: native("love.graphics.push") as () => void,
  pop: native("love.graphics.pop") as () => void,
  translate: native("love.graphics.translate") as (x: number, y: number) => void,
  scale: native("love.graphics.scale") as (sx: number, sy?: number) => void,
  rotate: native("love.graphics.rotate") as (angle: number) => void,
  getWidth: native("love.graphics.getWidth") as () => number,
  getHeight: native("love.graphics.getHeight") as () => number
};

export const timer = {
  getTime: native("love.timer.getTime") as () => number,
  getFPS: native("love.timer.getFPS") as () => number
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
  hideScreenKeyboard: native("love.keyboard.hideScreenKeyboard") as () => void
};

export const mouse = {
  getX: native("love.mouse.getX") as () => number,
  getY: native("love.mouse.getY") as () => number,
  isDown: native("love.mouse.isDown") as (button: number) => boolean,
  isCursorSupported: native("love.mouse.isCursorSupported") as () => boolean,
  getSystemCursor: native("love.mouse.getSystemCursor") as (type: string) => Cursor,
  setCursor: native("love.mouse.setCursor") as (cursor?: Cursor) => void,
  getCursor: native("love.mouse.getCursor") as () => Cursor | undefined,
  setGrabbed: native("love.mouse.setGrabbed") as (grabbed: boolean) => void,
  getGrabbed: native("love.mouse.getGrabbed") as () => boolean,
  isGrabSupported: native("love.mouse.isGrabSupported") as () => boolean,
  setRelativeMode: native("love.mouse.setRelativeMode") as (relative: boolean) => void,
  getRelativeMode: native("love.mouse.getRelativeMode") as () => boolean,
  isRelativeSupported: native("love.mouse.isRelativeSupported") as () => boolean
};

export const math = {
  isConvex: native("love.math.isConvex") as (...points: number[]) => boolean,
  newRandom: native("love.math.newRandom") as (seed?: number) => Random
};

export const filesystem = {
  /** True only after the save directory is proven durable. */
  flush: native("love.filesystem.flush") as () => boolean,
  /** True once reads can trust persisted storage (always on desktops). */
  isReady: native("love.filesystem.isReady") as () => boolean,
  /** True when ready and the record is absent; false while not ready. */
  isMissing: native("love.filesystem.isMissing") as (path: string) => boolean
};

export const event = {
  quit: native("love.event.quit") as () => void
};

export const window = {
  setTitle: native("love.window.setTitle") as (title: string) => void,
  setMode: native("love.window.setMode") as (width: number, height: number) => boolean
};

export interface Shape {
  getType: () => "circle" | "edge" | "polygon" | "chain";
  getRadius: () => number;
  getChildCount: () => number;
  testPoint: (x: number, y: number, angle: number, px: number, py: number) => boolean;
}

export const physics = {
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
  newPolygonShape: native("love.physics.newPolygonShape") as (
    ...vertices: number[]
  ) => Shape,
  newEdgeShape: native("love.physics.newEdgeShape") as (
    x1: number,
    y1: number,
    x2: number,
    y2: number
  ) => Shape,
  newChainShape: native("love.physics.newChainShape") as (
    loop: boolean,
    ...vertices: number[]
  ) => Shape
};

export interface SoundData {
  getSampleCount: () => number;
  getSampleRate: () => number;
  getDuration: () => number;
  getBitDepth: () => number;
  getChannelCount: () => number;
  getSample: (index: number, channel?: number) => number;
  setSample: (index: number, channelOrValue: number, value?: number) => void;
}

export interface Decoder {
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

export interface Source {
  getType: () => "static";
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
  newSource: native("love.audio.newSource") as (
    source: SoundData | string,
    mode?: "static"
  ) => Source,
  getVolume: native("love.audio.getVolume") as () => number,
  setVolume: native("love.audio.setVolume") as (volume: number) => void
};
