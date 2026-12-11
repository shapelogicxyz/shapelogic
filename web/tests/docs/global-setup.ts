// SPDX-License-Identifier: GPL-3.0-or-later
//
// The guide's screenshots open the fixtures as the engine saves them
// (helpers/saved-fixtures.ts), as the e2e tests do: a BurrTools file opened
// by its path would show the unsaved mark after its name in every picture.

import { useSavedFixtures } from '../helpers/saved-fixtures.ts';

export default function setup(): () => void {
  return useSavedFixtures('sl-docs');
}
