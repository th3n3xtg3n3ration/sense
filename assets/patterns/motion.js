app("Lamp", 360, 400)
let seconds = 0, speed = 1

function draw() {
  seconds += dt * speed
  const wave = Math.sin(seconds)  // goes slowly from -1 to 1 and back again
  const size = 80 + wave * 40     // so this goes from 40 to 120 and back again
  clear("#12141a")
  title(Math.cos(seconds) > 0 ? "It gets larger" : "It gets smaller")
  circle(180, 190, size, "#8e4ec6")
  const pressed = buttons(["Slower", "Faster"], 330)
  if (pressed === "Slower") speed = Math.max(0.5, speed - 0.5)
  if (pressed === "Faster") speed = Math.min(4, speed + 0.5)
}
