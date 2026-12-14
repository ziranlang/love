import { native } from "ziran";

/*
 * Ziran views inside a love game. `open` takes an element, or a function that
 * returns one, from any TSX, Lua or C module; `draw` lays it out and paints
 * it in a rectangle of the window. Pass the game's input on while the view
 * is open: each handler returns true when the view used the event.
 */

export const open: (view: unknown, fontPath?: string) => void = native("love.ui.open");
export const close: () => void = native("love.ui.close");
export const isOpen: () => boolean = native("love.ui.isOpen");
// The game owns the window cursor. True requests a hand over the hovered control.
export const draw: (x: number, y: number, width: number, height: number) => boolean =
  native("love.ui.draw");
export const mousepressed: (
  x: number,
  y: number,
  button: number,
  istouch?: boolean
) => boolean = native("love.ui.mousepressed");
export const mousemoved: (
  x: number,
  y: number,
  dx: number,
  dy: number,
  istouch?: boolean
) => boolean = native("love.ui.mousemoved");
export const mousereleased: (
  x: number,
  y: number,
  button: number,
  istouch?: boolean,
  presses?: number
) => boolean = native("love.ui.mousereleased");
export const wheelmoved: (x: number, y: number) => boolean =
  native("love.ui.wheelmoved");
export const keypressed: (key: string) => boolean = native("love.ui.keypressed");
export const textinput: (text: string) => boolean = native("love.ui.textinput");
export const back: () => boolean = native("love.ui.back");
