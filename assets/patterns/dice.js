app("Two Dice", 360, 340)
let dice = load([3, 5]), rolling = 0, step = 0

function roll() {
  rolling = 0.6
}

function die(value, x, y) {
  rect(x, y, 100, 100, "#f4f4f5", 18)
  const spots = [[], [4], [0, 8], [0, 4, 8], [0, 2, 6, 8], [0, 2, 4, 6, 8], [0, 2, 3, 5, 6, 8]][value]
  for (const s of spots) circle(x + 26 + (s % 3) * 24, y + 26 + Math.floor(s / 3) * 24, 9, "#16181d")
}

function draw() {
  clear("#12141a")
  if (rolling > 0) {
    rolling -= dt
    step += dt
    if (step > 0.07 || rolling <= 0) {
      step = 0
      dice = [random(1, 6), random(1, 6)]
      save(dice)
    }
  }
  title(rolling > 0 ? "..." : "Total: " + (dice[0] + dice[1]))
  die(dice[0], 60, 90)
  die(dice[1], 200, 90)
  if (buttons(["Roll"], 250) && rolling <= 0) roll()
}
