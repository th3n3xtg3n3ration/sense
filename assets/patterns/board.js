app("Four in a Row", 420, 480)
const N = 6, NEED = 4, SIZE = 60, LEFT = 30, TOP = 70  // N x N places, NEED in a row wins
let cells = Array(N * N).fill(""), player = "A", winner = ""

function owner(x, y) { return x >= 0 && y >= 0 && x < N && y < N ? cells[y * N + x] : "" }

function wins(x, y) {
  for (const [dx, dy] of [[1, 0], [0, 1], [1, 1], [1, -1]]) {
    let count = 1
    for (const s of [1, -1])
      for (let k = 1; owner(x + dx * k * s, y + dy * k * s) === player; k++) count++
    if (count >= NEED) return true
  }
  return false
}

function tap(mx, my) {
  const x = Math.floor((mx - LEFT) / SIZE), y = Math.floor((my - TOP) / SIZE)
  if (winner || x < 0 || y < 0 || x >= N || y >= N || cells[y * N + x]) return
  cells[y * N + x] = player
  if (wins(x, y)) winner = player
  else if (!cells.includes("")) winner = "nobody"
  else player = player === "A" ? "B" : "A"
}

function draw() {
  clear("#12141a")
  text(winner ? "The winner: " + winner : "It is the turn of " + player, LEFT + N * SIZE / 2, 20, 24, "white", "center")
  for (let y = 0; y < N; y++)
    for (let x = 0; x < N; x++)
      box(cells[y * N + x], LEFT + x * SIZE + 2, TOP + y * SIZE + 2, SIZE - 4, SIZE - 4, cells[y * N + x] === "A" ? "#e5484d" : cells[y * N + x] === "B" ? "#3b82f6" : "#262a33")
  if (button("New game", LEFT + N * SIZE / 2 - 70, TOP + N * SIZE + 10, 140, 36, "#3b82f6")) { cells.fill(""); winner = ""; player = "A" }
}
