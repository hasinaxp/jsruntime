var iterations = 100000;
var total = 0;

for (var i = 0; i < iterations; i++) {
    total = total + i;
    if (i % 10000 == 0) {
        console.log(`Iteration: ${i}, Total: ${total}`);
    }

}


const fib = (n) => {
  if (n <= 1) return n;
  return fib(n - 1) + fib(n - 2);
}

console.log("fibonacci of 10 is: ");
for (let i = 0; i < 10; i++) {
  console.log(fib(i));
}