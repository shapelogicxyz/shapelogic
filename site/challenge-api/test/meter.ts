// SPDX-License-Identifier: GPL-3.0-or-later
//
// A D1 database that counts what the Worker asks of it: the queries, and
// the rows each one read and wrote as D1 reports them (`meta.rows_read`,
// what the free plan's 5 million rows a day are counted in). A test gives
// it to the Worker in place of its own binding (`call`'s `env`), so what a
// request costs can be asserted, not only what it answers.

/** A database that counts, and what it counted since the last `reset`. */
export interface Meter {
  db: D1Database;
  /** The statements run (a batch counts each of its statements). */
  queries: number;
  /** The rows they read, and wrote. */
  read: number;
  written: number;
  reset(): void;
}

/** `db` behind a count of its queries and their rows. */
export function metered(db: D1Database): Meter {
  // the statements handed out, and the real one behind each
  const real = new WeakMap<object, D1PreparedStatement>();
  const meter: Meter = {
    db,
    queries: 0,
    read: 0,
    written: 0,
    reset(): void {
      meter.queries = 0;
      meter.read = 0;
      meter.written = 0;
    },
  };
  const count = <T>(result: D1Result<T>): D1Result<T> => {
    meter.queries++;
    meter.read += result.meta.rows_read;
    meter.written += result.meta.rows_written;
    return result;
  };
  const wrap = (statement: D1PreparedStatement): D1PreparedStatement => {
    const counted = {
      bind: (...values: unknown[]) => wrap(statement.bind(...values)),
      all: async <T>() => count(await statement.all<T>()),
      run: async <T>() => count(await statement.run<T>()),
      first: async (column?: string) => {
        const [row] = count(await statement.all()).results;
        return row === undefined ? null : column === undefined ? row : (row[column] ?? null);
      },
    } as unknown as D1PreparedStatement;
    real.set(counted, statement);
    return counted;
  };
  meter.db = {
    prepare: (sql: string) => wrap(db.prepare(sql)),
    batch: async <T>(statements: D1PreparedStatement[]) =>
      (await db.batch<T>(statements.map((s) => real.get(s) ?? s))).map(count),
  } as unknown as D1Database;
  return meter;
}
