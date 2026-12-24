app("2048", 400, 500)

const colors = { 2: "#eee4da", 4: "#ede0c8", 8: "#f2b179", 16: "#f59563", 32: "#f67c5f", 64: "#f65e3b",
  128: "#edcf72", 256: "#edcc61", 512: "#edc850", 1024: "#edc53f", 2048: "#edc22e" }
let saved = load({ best: 0 }), board, score, over

function start() {
  board = Array.from({ length: 4 }, () => [0, 0, 0, 0])
  score = 0, over = false
  drop(), drop()
}

function drop() {
  const free = []
  board.forEach((row, y) => row.forEach((v, x) => { if (!v) free.push([x, y]) }))
  if (free.length === 0) return
  const [x, y] = free[Math.floor(random(free.length))]
  board[y][x] = random() < 0.9 ? 2 : 4
}

function slide(row) {
  const tiles = row.filter(v => v), out = []
  while (tiles.length) {
    const v = tiles.shift()
    if (tiles[0] === v) {
      tiles.shift()
      out.push(v * 2)
      score += v * 2
    } else out.push(v)
  }
  while (out.length < 4) out.push(0)
  return out
}

const turn = b => b[0].map((_, x) => b.map(row => row[x]))
const flip = b => b.map(row => [...row].reverse())

function move(k) {
  const before = JSON.stringify(board)
  if (k === "ArrowLeft") board = board.map(slide)
  if (k === "ArrowRight") board = flip(flip(board).map(slide))
  if (k === "ArrowUp") board = turn(turn(board).map(slide))
  if (k === "ArrowDown") board = turn(flip(flip(turn(board)).map(slide)))
  if (JSON.stringify(board) === before) return
  drop()
  if (score > saved.best) save(saved = { best: score })
}

function stuck() {
  for (let y = 0; y < 4; y++)
    for (let x = 0; x < 4; x++) {
      const v = board[y][x]
      if (!v || (x < 3 && board[y][x + 1] === v) || (y < 3 && board[y + 1][x] === v)) return false
    }
  return true
}

function key(k) {
  if (!over && k.startsWith("Arrow")) {
    move(k)
    over = stuck()
  }
}

function draw() {
  clear("#faf8ef")
  text("2048", 20, 14, 40, "#776e65")
  text("Score " + score, 270, 16, 14, "#776e65", "right")
  text("Best " + saved.best, 270, 38, 14, "#a59b90", "right")
  if (button("New game", 284, 22, 96, 36, "#8f7a66")) start()
  rect(20, 80, 360, 360, "#bbada0", 10)
  board.forEach((row, y) => row.forEach((v, x) => {
    rect(30 + x * 87, 90 + y * 87, 79, 79, v ? colors[v] || "#3c3a32" : "#cdc1b4", 7)
    if (v) text(v, 69 + x * 87, 112 + y * 87, 28, v < 8 ? "#776e65" : "white", "center")
  }))
  text(over ? "No moves are left" : "Use the arrow keys", 200, 456, 14, "#776e65", "center")
}

start()
