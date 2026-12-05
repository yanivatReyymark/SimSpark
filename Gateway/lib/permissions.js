'use strict';
// Roles and the minimum role per command (Docs/ScenarioAPI.md, section 3.4).

const ROLES = ['viewer', 'uut-operator', 'operator', 'admin'];

const rank = (role) => ROLES.indexOf(role);

/** Minimum role for a command type; null = not allowed through the gateway. */
function requiredRole(type) {
  if (type === 'scenario.list' || type === 'view.focus' || type === 'view.streamMode' || type === 'view.keyboard') return 'viewer';
  if (/^(clock|entity|route)\./.test(type)) return 'operator';
  if (type === 'scenario.save' || type === 'scenario.load' || type === 'scenario.setStartup' || type === 'view.edit') return 'operator';
  return null;
}

function canRun(role, type) {
  const needed = requiredRole(type);
  return needed !== null && rank(role) >= rank(needed);
}

module.exports = { ROLES, rank, requiredRole, canRun };
