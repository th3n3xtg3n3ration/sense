app("Galaxy", 720, 520)

const stars = Array.from({ length: 420 }, (_, i) => ({
  arm: i % 3, far: random(8, 240), off: random(-0.35, 0.35), size: random(0.6, 2.2), hue: random(190, 330)
}))
let speed = 1, turn = 0, last = 0

function draw() {
  turn += (time - last) * speed
  last = time
  clear("#07080f")
  const cx = width / 2, cy = height / 2, tilt = 0.35 + mouseY / height * 0.6
  for (const s of stars) {
    const a = s.arm * 2.094 + s.off + s.far / 55 - turn * 30 / (s.far + 40)
    const x = cx + Math.cos(a) * s.far * 1.35, y = cy + Math.sin(a) * s.far * tilt
    circle(x, y, s.size, `hsl(${s.hue}, 80%, ${88 - s.far / 6}%)`)
  }
  for (let r = 26; r > 0; r -= 5) circle(cx, cy, r, "#fff2c418")
  circle(cx, cy, 7, "#fffbe8")
  text("Move the mouse to tilt it, click to change the speed", 16, height - 28, 12, "#8b8d98")
}

function tap() {
  speed = speed > 3 ? 0.5 : speed * 2
}
