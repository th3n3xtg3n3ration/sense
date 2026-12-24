app("Focus", 360, 460)

let minutes = load({ minutes: 25 }).minutes
let left = minutes * 60, running = false, last = 0

function draw() {
  if (running) left = Math.max(0, left - (time - last))
  last = time
  if (left === 0) running = false
  const done = 1 - left / (minutes * 60), x = width / 2, y = 180
  for (let i = 0; i < 60; i++) {
    const a = i / 60 * Math.PI * 2 - Math.PI / 2
    const color = i / 60 < done ? "#f76b15" : "#8b8d9855"
    line(x + Math.cos(a) * 112, y + Math.sin(a) * 112, x + Math.cos(a) * 128, y + Math.sin(a) * 128, color, 4)
  }
  const s = Math.ceil(left)
  text(`${Math.floor(s / 60)}:${String(s % 60).padStart(2, "0")}`, x, y - 24, 40, undefined, "center")
  text(left === 0 ? "Well done" : running ? "Stay with it" : "Ready", x, y + 34, 14, "gray", "center")
  if (button(running ? "Pause" : "Start", x - 80, 340, 160, 44, "#f76b15")) running = !running && left > 0
  const choices = [5, 15, 25, 45]
  choices.forEach((m, i) => {
    if (button(m + " min", 24 + i * 80, 402, 72, 32)) {
      minutes = m, left = m * 60, running = false
      save({ minutes })
    }
  })
}
