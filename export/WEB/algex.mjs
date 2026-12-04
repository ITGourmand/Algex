import createAlgexCore from './algex-core.mjs';
import { bindAlgex } from './algex-api.mjs';

export { AlgexBudgetError, AlgexCompileError, AlgexError, Pattern, bindAlgex } from './algex-api.mjs';

export async function loadAlgex(moduleOptions = {}) {
    const core = await createAlgexCore(moduleOptions);
    return bindAlgex({
        call: (name, ...args) => core[`_${name}`](...args),
        memory: () => core.HEAPU8,
    });
}
