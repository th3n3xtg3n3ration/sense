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
  text(left === 0 ? "Your egg is ready" : "Egg timer", 170, 20, 24, "white", "center")
  box(show(left), 60, 70, 220, 100, "#262a33", "white", 40)
  rect(60, 186, 220 * left / 180, 6, "#3b82f6", 3)
  if (button(running ? "Pause" : "Start", 30, 226, 130, 44, "#3b82f6")) running = !running
  if (button("Reset", 180, 226, 130, 44, "#3a3f4b")) {
    left = 180
    running = false
  }
}
