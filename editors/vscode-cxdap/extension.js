// SPDX-License-Identifier: Apache-2.0
'use strict';
const vscode = require('vscode');

function activate(context) {
    context.subscriptions.push(vscode.debug.registerDebugConfigurationProvider('cxdap', {
        resolveDebugConfiguration(folder, configuration) {
            if (configuration.request !== 'launch' || !configuration.program) {
                vscode.window.showErrorMessage('CXDBG needs a launch configuration with an explicit local program.');
                return undefined;
            }
            if (folder && folder.uri.scheme !== 'file') {
                vscode.window.showErrorMessage('CXDAP requires a local file workspace.');
                return undefined;
            }
            configuration.type = 'cxdap';
            configuration.args = configuration.args || [];
            if (configuration.stopOnEntry === undefined) configuration.stopOnEntry = true;
            return configuration;
        }
    }));
    context.subscriptions.push(vscode.debug.registerDebugAdapterDescriptorFactory('cxdap', {
        createDebugAdapterDescriptor(session) {
            const folder = session.workspaceFolder;
            const configuration = session.configuration;
            const root = configuration.workspaceRoot || (folder && folder.uri.fsPath);
            if (!root || root.startsWith('\\\\') || root.startsWith('//')) throw new Error('Choose a local workspaceRoot for CXDAP.');
            const settings = vscode.workspace.getConfiguration('cxdap', folder && folder.uri);
            const standalone = settings.get('launcher', 'cx') === 'standalone';
            const command = settings.get('command', '') || (standalone ? 'cxdap' : 'cx');
            const args = standalone ? ['--stdio'] : ['dap', '--backend', 'cxdap'];
            args.push('--root', root);
            return new vscode.DebugAdapterExecutable(command, args, {cwd: root});
        }
    }));
}
module.exports = {activate};
