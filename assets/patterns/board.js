app("Four in a Row", 420, 480)
const N = 6, SIZE = 60, LEFT = 30, TOP = 70
let cells = Array(N * N).fill(""), player = "red", winner = ""

function owner(x, y) { return x >= 0 && y >= 0 && x < N && y < N ? cells[y * N + x] : "" }

function wins(x, y) {
  for (const [dx, dy] of [[1, 0], [0, 1], [1, 1], [1, -1]]) {
    let count = 1
    for (const s of [1, -1])
      for (let k = 1; owner(x + dx * k * s, y + dy * k * s) === player; k++) count++
    if (count >= 4) return true
  }
  return false
}

function tap(mx, my) {
  const x = Math.floor((mx - LEFT) / SIZE), y = Math.floor((my - TOP) / SIZE)
  if (winner || x < 0 || y < 0 || x >= N || y >= N || cells[y * N + x]) return
  cells[y * N + x] = player
  if (wins(x, y)) winner = player
  else if (!cells.includes("")) winner = "nobody"
  else player = player === "red" ? "gold" : "red"
}

function draw() {
  clear("#12141a")
  text(winner ? "The winner: " + winner : "It is the turn of " + player, 210, 20, 24, "white", "center")
  for (let y = 0; y < N; y++)
    for (let x = 0; x < N; x++)
      box("", LEFT + x * SIZE + 2, TOP + y * SIZE + 2, SIZE - 4, SIZE - 4, cells[y * N + x] || "#262a33")
  if (button("New game", 140, 436, 140, 36, "#3b82f6")) { cells.fill(""); winner = ""; player = "red" }
}
