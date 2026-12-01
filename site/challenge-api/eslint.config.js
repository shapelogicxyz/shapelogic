// SPDX-License-Identifier: GPL-3.0-or-later
//
// ESLint as the front end has it (web/eslint.config.js): typescript-eslint's
// strict, type-checked rules. The Worker (src/, test/) runs in workerd: no
// Node there; the scripts and Vitest's config run in Node.

import js from '@eslint/js';
import { defineConfig } from 'eslint/config';
import tseslint from 'typescript-eslint';

export default defineConfig(
  { ignores: ['node_modules/', '.wrangler/', 'eslint.config.js'] },
  js.configs.recommended,
  tseslint.configs.strictTypeChecked,
  tseslint.configs.stylisticTypeChecked,
  {
    languageOptions: {
      parserOptions: {
        project: ['./tsconfig.json', './tsconfig.scripts.json'],
        tsconfigRootDir: import.meta.dirname,
      },
    },
    rules: {
      '@typescript-eslint/restrict-template-expressions': ['error', { allowNumber: true }],
      '@typescript-eslint/consistent-type-definitions': 'off',
      '@typescript-eslint/no-unnecessary-type-parameters': 'off',
      'no-restricted-globals': ['error', 'name', 'event'],
    },
  },
  {
    files: ['src/**/*.ts', 'test/**/*.ts'],
    rules: {
      'no-restricted-imports': [
        'error',
        { patterns: [{ group: ['node:*'], message: 'the Worker runs in workerd, not Node' }] },
      ],
      'no-restricted-globals': ['error', 'name', 'event', 'process', 'Buffer', 'require'],
    },
  },
);
