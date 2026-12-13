let x = input();
let cond = true;
if (cond) {
    x = sanitize_sql(x);
} else {
    x = 10;
}
query(x);
