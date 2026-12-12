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
  getType: () => string;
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

export interface GlyphData {
  getGlyph: () => number;
  getGlyphString: () => string;
  getAdvance: () => number;
  getWidth: () => number;
  getHeight: () => number;
  getFormat: () => string;
  getSize: () => number;
  getString: () => string;
}

export interface Rasterizer {
  getGlyphData: (code: string | number) => GlyphData;
  getGlyphCount: () => number;
  getAdvance: () => number;
  getAscent: () => number;
  getDescent: () => number;
  getHeight: () => number;
  getLineHeight: () => number;
  hasGlyphs: (text: string | number) => boolean;
}

export const font = {
  newRasterizer: native("love.font.newRasterizer") as (
    source?: string | Resource | number,
    size?: number
  ) => Rasterizer,
  newTrueTypeRasterizer: native("love.font.newTrueTypeRasterizer") as (
    source?: string | Resource | number,
    size?: number
  ) => Rasterizer,
  newGlyphData: native("love.font.newGlyphData") as (
    raster: Rasterizer,
    code: string | number
  ) => GlyphData
};

export interface Text {
  add: (text: string, x?: number, y?: number) => number;
  addf: (text: string, limit: number, align: string, x?: number, y?: number) => number;
  set: (text: string) => void;
  setf: (text: string, limit: number, align: string) => void;
  clear: () => void;
  getFont: () => Font;
  setFont: (font: Font) => void;
  getWidth: (index?: number) => number;
  getHeight: (index?: number) => number;
}

export interface SpriteBatch {
  add: (x?: number, y?: number, rotation?: number, sx?: number, sy?: number) => number;
  set: (index: number, x: number, y: number) => void;
  clear: () => void;
  flush: () => void;
  getBufferSize: () => number;
  getCount: () => number;
  getTexture: () => Image;
  setTexture: (image: Image) => void;
  setColor: (r: number, g: number, b: number, a?: number) => void;
  setDrawRange: (start?: number, count?: number) => void;
}

export type MeshMode = "points" | "fan" | "strip" | "triangles";

export interface Mesh {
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
}

export type CompareMode =
  "always" | "never" | "equal" | "notequal" | "less" | "lequal" | "greater" | "gequal";
export const graphics = {
  newMesh: native("love.graphics.newMesh") as (
    vertices: number,
    mode?: MeshMode
  ) => Mesh,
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
    image: Image | ParticleSystem | Text | SpriteBatch | Mesh,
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

export const joystick = {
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

export interface World {
  update: (dt: number) => void;
  getBodyCount: () => number;
  getJointCount: () => number;
  getContactCount: () => number;
  setGravity: (x: number, y: number) => void;
  isLocked: () => boolean;
  destroy: () => void;
  isDestroyed: () => boolean;
}

export interface Body {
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
  applyForce: (x: number, y: number) => void;
  applyLinearImpulse: (x: number, y: number) => void;
  destroy: () => void;
  isDestroyed: () => boolean;
}

export interface Fixture {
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
}

export interface Joint {
  getType: () => string;
  getCollideConnected: () => boolean;
  destroy: () => void;
  isDestroyed: () => boolean;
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
  newFrictionJoint: native("love.physics.newFrictionJoint") as (
    a: Body,
    b: Body,
    x: number,
    y: number,
    collide?: boolean
  ) => Joint,
  newRevoluteJoint: native("love.physics.newRevoluteJoint") as (
    a: Body,
    b: Body,
    x: number,
    y: number,
    collide?: boolean
  ) => Joint,
  newWeldJoint: native("love.physics.newWeldJoint") as (
    a: Body,
    b: Body,
    x: number,
    y: number,
    collide?: boolean
  ) => Joint,
  newWheelJoint: native("love.physics.newWheelJoint") as (
    a: Body,
    b: Body,
    x: number,
    y: number,
    ax: number,
    ay: number,
    collide?: boolean
  ) => Joint,
  newPrismaticJoint: native("love.physics.newPrismaticJoint") as (
    a: Body,
    b: Body,
    x: number,
    y: number,
    ax: number,
    ay: number,
    collide?: boolean
  ) => Joint,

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
