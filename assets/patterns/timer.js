app("Egg Timer", 340, 300)
let left = 180, running = false  // left is in seconds

function show(s) {
  const minutes = Math.floor(s / 60), seconds = Math.floor(s % 60)
  return minutes + ":" + String(seconds).padStart(2, "0")
}

function draw() {
  if (running) left = Math.max(0, left - dt)  // dt is in seconds too
  if (left === 0) running = false
  clear("#12141a")
  title(left === 0 ? "Your egg is ready" : "Egg timer")
  box(show(left), 60, 70, 220, 100, "#262a33", "white", 40)
  rect(60, 186, 220 * left / 180, 6, "#3b82f6", 3)
  const pressed = buttons([running ? "Pause" : "Start", "Reset"], 226)
  if (pressed === "Start") running = true
  if (pressed === "Pause") running = false
  if (pressed === "Reset") {
    left = 180
    running = false
  }
}
