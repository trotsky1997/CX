import * as vscode from 'vscode';
import {
  LanguageClient,
  LanguageClientOptions,
  ServerOptions,
  TransportKind
} from 'vscode-languageclient/node';

let client: LanguageClient | undefined;
let clientStarting: Promise<void> | undefined;
let disposed = false;

function settingString(section: string, key: string): string {
  return vscode.workspace.getConfiguration(section).get<string>(key, '').trim();
}

function cxExecutable(): string {
  return settingString('cx', 'executable') || 'cx';
}

function workspaceRoot(): string | undefined {
  const folder = vscode.workspace.workspaceFolders?.[0];
  return folder?.uri.scheme === 'file' ? folder.uri.fsPath : undefined;
}

function lspServerOptions(): ServerOptions {
  const args = ['protocol', 'serve', '--kind', 'lsp'];
  const root = workspaceRoot();
  if (root) {
    args.push('--root', root);
  }
  const facts = settingString('cx', 'facts');
  if (facts) {
    args.push('--facts', facts);
  }
  return {
    command: cxExecutable(),
    args,
    transport: TransportKind.stdio
  };
}

function makeLanguageClient(): LanguageClient {
  const options: LanguageClientOptions = {
    documentSelector: [
      { language: 'cpp', scheme: 'file' },
      { language: 'cpp2', scheme: 'file' }
    ],
    synchronize: {
      fileEvents: vscode.workspace.createFileSystemWatcher('**/*.{h,hpp,hh,c,cc,cpp,cxx,ixx}')
    },
    outputChannelName: 'CX Language Server'
  };
  return new LanguageClient('cx', 'CX Language Server', lspServerOptions(), options);
}

async function startLanguageServer(): Promise<void> {
  if (disposed) {
    return;
  }
  if (!vscode.workspace.isTrusted) {
    throw new Error('The CX language server requires a trusted workspace.');
  }
  if (client?.isRunning()) {
    return;
  }
  if (clientStarting) {
    return clientStarting;
  }

  const nextClient = makeLanguageClient();
  client = nextClient;
  clientStarting = nextClient.start().then(() => undefined).catch(error => {
    if (client === nextClient) {
      client = undefined;
    }
    throw error;
  }).finally(() => {
    clientStarting = undefined;
  });
  return clientStarting;
}

async function stopLanguageServer(): Promise<void> {
  const stopping = client;
  client = undefined;
  if (stopping) {
    await stopping.stop();
  }
}

class CxDebugAdapterDescriptorFactory implements vscode.DebugAdapterDescriptorFactory {
  createDebugAdapterDescriptor(
    _session: vscode.DebugSession,
    executable: vscode.DebugAdapterExecutable | undefined
  ): vscode.ProviderResult<vscode.DebugAdapterDescriptor> {
    if (!vscode.workspace.isTrusted) {
      throw new Error('CX debugging requires a trusted workspace.');
    }
    if (executable) {
      return executable;
    }

    const configuration = _session.configuration;
    const backend = typeof configuration.backend === 'string' && configuration.backend.trim()
      ? configuration.backend.trim()
      : settingString('cx', 'debugBackend');
    if (!backend) {
      throw new Error('Set cx.debugBackend or provide "backend" in the launch configuration.');
    }
    const adapter = typeof configuration.adapter === 'string' && configuration.adapter.trim()
      ? configuration.adapter.trim()
      : settingString('cx', 'debugAdapter');
    const args = ['dap', '--backend', backend];
    if (adapter) {
      args.push('--adapter', adapter);
    }
    return new vscode.DebugAdapterExecutable(cxExecutable(), args, {
      cwd: workspaceRoot()
    });
  }
}

function createBuildTask(context: vscode.ExtensionContext, script: string): vscode.Task {
  const execution = new vscode.ProcessExecution('npm', ['run', script], {
    cwd: context.extensionPath
  });
  const task = new vscode.Task(
    { type: 'cx-extension', script },
    vscode.TaskScope.Workspace,
    `CX Extension: ${script}`,
    'cx',
    execution
  );
  task.source = 'cx';
  return task;
}

async function runScript(context: vscode.ExtensionContext, script: string): Promise<void> {
  const task = createBuildTask(context, script);
  await vscode.tasks.executeTask(task);
}

export async function activate(context: vscode.ExtensionContext): Promise<void> {
  disposed = false;
  context.subscriptions.push(
    vscode.commands.registerCommand('cx.start', async () => {
      try {
        await startLanguageServer();
      } catch (error) {
        void vscode.window.showErrorMessage(`Unable to start CX language server: ${String(error)}`);
      }
    }),
    vscode.commands.registerCommand('cx.stop', async () => {
      await stopLanguageServer();
    }),
    vscode.commands.registerCommand('cx.build', () => runScript(context, 'build')),
    vscode.commands.registerCommand('cx.check', () => runScript(context, 'check')),
    vscode.commands.registerCommand('cx.run', () => runScript(context, 'run')),
    vscode.commands.registerCommand('cx.test', () => runScript(context, 'test')),
    vscode.debug.registerDebugAdapterDescriptorFactory('cx', new CxDebugAdapterDescriptorFactory()),
    vscode.workspace.onDidGrantWorkspaceTrust(() => {
      if (vscode.workspace.textDocuments.some(document => document.languageId === 'cpp' || document.languageId === 'cpp2')) {
        void startLanguageServer().catch(error => {
          void vscode.window.showErrorMessage(`Unable to start CX language server: ${String(error)}`);
        });
      }
    }),
    { dispose: () => { disposed = true; } },
    { dispose: () => { void stopLanguageServer(); } }
  );

  if (vscode.workspace.isTrusted && vscode.workspace.textDocuments.some(document => document.languageId === 'cpp' || document.languageId === 'cpp2')) {
    await startLanguageServer();
  }
}

export async function deactivate(): Promise<void> {
  disposed = true;
  await stopLanguageServer();
}
