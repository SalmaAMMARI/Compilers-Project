let raw = input();
let sql_only = sanitize_sql(raw);
render(sql_only);
