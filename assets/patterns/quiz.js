app("Animal Quiz", 400, 400)
const questions = [
  { ask: "Which animal is the largest?", answers: ["Blue whale", "Elephant", "Giraffe"], right: "Blue whale" },
  { ask: "How many legs has a spider?", answers: ["Six", "Eight", "Ten"], right: "Eight" },
  { ask: "Which bird cannot fly?", answers: ["Swan", "Eagle", "Ostrich"], right: "Ostrich" }
]
let at = 0, points = 0, chosen = null

function draw() {
  clear("#12141a")
  if (at === questions.length) {
    title("You have " + points + " of " + questions.length)
    if (buttons(["Play again"], 200)) { at = 0; points = 0 }
    return
  }
  const q = questions[at]
  title(q.ask)
  text("Question " + (at + 1) + " of " + questions.length, 200, 60, 14, "#9aa0ac", "center")
  q.answers.forEach((answer, i) => {  // one below the other
    const y = 110 + i * 60
    const color = !chosen ? "#262a33" : answer === q.right ? "#30a46c" : answer === chosen ? "#e5484d" : "#262a33"
    if (button(answer, 40, y, 320, 48, color) && !chosen) {
      chosen = answer
      if (answer === q.right) points++
    }
  })
  if (chosen && buttons(["Next"], 320)) { at++; chosen = null }
}
