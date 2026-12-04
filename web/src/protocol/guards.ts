/** Small runtime type guards for JSON from the server; the protocol types are checked against them. */
export type Guard<T> = (value: unknown) => value is T;

type Guarded<G> = G extends Guard<infer T> ? T : never;

export const isString: Guard<string> = (value): value is string => typeof value === "string";

export const isNumber: Guard<number> = (value): value is number => typeof value === "number" && Number.isFinite(value);

export const isInteger: Guard<number> = (value): value is number => Number.isInteger(value);

export const literal =
  <const L extends string>(expected: L): Guard<L> =>
  (value): value is L =>
    value === expected;

export const oneOf =
  <const L extends string>(...options: readonly L[]): Guard<L> =>
  (value): value is L =>
    options.some((option) => option === value);

export const nullable =
  <T>(guard: Guard<T>): Guard<T | null> =>
  (value): value is T | null =>
    value === null || guard(value);

export const arrayOf =
  <T>(guard: Guard<T>): Guard<T[]> =>
  (value): value is T[] =>
    Array.isArray(value) && value.every((item) => guard(item));

const isRecord = (value: unknown): value is Record<string, unknown> =>
  typeof value === "object" && value !== null && !Array.isArray(value);

/** An object with exactly these fields: a missing or an unknown field fails. */
export const objectOf =
  <Shape extends Record<string, Guard<unknown>>>(shape: Shape): Guard<{ [K in keyof Shape]: Guarded<Shape[K]> }> =>
  (value): value is { [K in keyof Shape]: Guarded<Shape[K]> } =>
    isRecord(value) &&
    Object.keys(value).every((key) => key in shape) &&
    Object.entries(shape).every(([key, guard]) => key in value && guard(value[key]));

/** An object with exactly the `required` fields and any of the `optional` ones, and no others. */
export const objectWithOptional =
  <Required extends Record<string, Guard<unknown>>, Optional extends Record<string, Guard<unknown>>>(
    required: Required,
    optional: Optional,
  ): Guard<{ [K in keyof Required]: Guarded<Required[K]> } & { [K in keyof Optional]?: Guarded<Optional[K]> }> =>
  (value): value is { [K in keyof Required]: Guarded<Required[K]> } & { [K in keyof Optional]?: Guarded<Optional[K]> } =>
    isRecord(value) &&
    Object.entries(value).every(([key, field]) => key in required || optional[key]?.(field) === true) &&
    Object.entries(required).every(([key, guard]) => key in value && guard(value[key]));

/** An object whose fields may be left out, but never unknown ones. */
export const partialObjectOf =
  <Shape extends Record<string, Guard<unknown>>>(shape: Shape): Guard<{ [K in keyof Shape]?: Guarded<Shape[K]> }> =>
  (value): value is { [K in keyof Shape]?: Guarded<Shape[K]> } =>
    isRecord(value) && Object.entries(value).every(([key, field]) => shape[key]?.(field) === true);

export const anyOf =
  <T>(...guards: readonly Guard<T>[]): Guard<T> =>
  (value): value is T =>
    guards.some((guard) => guard(value));
