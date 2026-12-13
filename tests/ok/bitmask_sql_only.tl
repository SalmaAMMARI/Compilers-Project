let raw = input();
let sql_safe = sanitize_sql(raw);
query(sql_safe);
