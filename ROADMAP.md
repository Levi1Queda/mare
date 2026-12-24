# Maré · Roadmap para a 1.0

Plano de estabilização do Maré. As versões indicam a ordem de entrega. Cada etapa termina quando os itens estão verificados. Registre o commit, o ambiente e o resultado dos testes na release correspondente.

**Meta da 1.0** — Usar o Maré diariamente com aplicativos Wayland nativos, preservando as larguras das colunas, o acesso às janelas e o controle da sessão ao trocar de workspace, monitor ou terminal virtual.

O fork do neuSWC é a referência para a 1.0. O upstream deve continuar compilando e passando nos testes das funções compartilhadas. As diferenças ficam explícitas no [README](README.md). A sweetbar continua opcional.

## 0.1.1 · Base inicial

- [x] Rolagem horizontal, larguras independentes, janelas flutuantes, maximização e tela cheia.
- [x] Workspaces independentes e movimentação entre monitores já conectados.
- [x] Testes em memória com um e dois monitores e verificação de limpeza de dispositivos com seat simulado nas duas variantes.
- [x] Alvos de benchmark, instalação, desinstalação e distribuição com fontes das dependências.

## 0.2.0 · Proteger o comportamento atual

- [x] Executar `make check-both` e `make check-sanitize` a cada push e pull request no [GitHub Actions](.github/workflows/check.yml). Guardar versões dos pacotes e logs dos testes.
- [x] Em [tests/features.sh](tests/features.sh), medir as larguras antes e depois de abrir a terceira janela, rolar até as duas extremidades e voltar. Repetir com uma largura personalizada.
- [x] Fechar a janela focada durante um arrasto e mover a última janela de um workspace para outro. Verificar que o próximo atalho atua na janela esperada e que um workspace vazio não retém foco.
- [x] Rodar os cenários com AddressSanitizer e UndefinedBehaviorSanitizer. Investigar cada alerta e corrigir os erros reproduzíveis no Maré.

**Validação local** — As duas variantes passaram em compilação limpa no Fedora 45. Reduzir as duas primeiras colunas de 480 para 472 pixels ao abrir a terceira fez o teste falhar em ambas. O fork passou sem supressões. Os vazamentos encontrados no upstream ficaram restritos à gestão de buffers, estados XDG, botões e atualização pendente do neuSWC. As [exceções do LeakSanitizer](tests/upstream.supp) valem apenas para os testes gráficos dessa variante.

## 0.3.0 · Preservar janelas ao trocar de monitor

- [x] **Migração em memória.** Transferir as colunas para o workspace de mesmo número, depois das janelas que já estavam no destino. Manter a ordem, ajustar flutuantes à área visível e cancelar arrastos.
- [x] Remover a saída ativa e a inativa, inclusive com workspaces diferentes e tela cheia oculta. Preservar as janelas quando não há saídas e testar o fechamento da janela focada nesse intervalo.
- [x] Verificar o foco do teclado, as mensagens do FIFO e os eventos de `ext-workspace-v1` com um [cliente Wayland de teste](tests/bar.c). Alternar dez vezes entre 960×540 e 400×300 em [tests/features.sh](tests/features.sh).
- [x] Implementar no [patch do fork](patches/neuswc-hotplug.patch) a detecção de mudanças por udev e a reavaliação dos conectores DRM. Cobrir mudança do modo preferido, reuso de CRTC e conclusão tardia de quadros em [tests/drm.c](tests/drm.c).
- [ ] **Hardware.** Com a versão de desenvolvimento do fork, conectar e desconectar um monitor dez vezes, usando resoluções diferentes. Repetir durante um arrasto, com tela cheia e com workspaces distintos. Conferir imagem, barra, ordem das colunas e foco com o teclado. Confirmar que cada janela continua acessível uma única vez e que a sessão não reinicia.

**Validação local** — Fedora 45, fork `162bf77` com patch local e upstream `0a80f1f`. Os alvos `make check-both` e `make check-sanitize` passaram nas duas variantes. No fork, o teste em memória cria e destrói saídas do backend. No upstream, as saídas são fixas e o teste aciona os callbacks de layout. O teste DRM usa conectores simulados. A 0.3.0 permanece em desenvolvimento até a verificação física no fork.

## 0.4 · Recuperar a sessão e os dispositivos

- [ ] Iniciar por TTY e gerenciador de login. Trocar de terminal virtual e voltar, suspender e retomar, desconectar e reconectar teclado e mouse.
- [ ] Testar a sessão sem sweetbar, com encerramento inesperado da barra e com falha ao abrir o terminal ou launcher. Confirmar que os atalhos restantes funcionam e os erros identificam o programa.
- [ ] Encerrar pelo atalho e por SIGTERM. Conferir a liberação dos dispositivos, a limpeza do FIFO da barra e o início imediato de uma nova sessão.

**Saída** — Completar a sequência em hardware real, registrar GPU, driver e gerenciador de seat e verificar imagem, foco e entrada após cada retorno.

## 0.5 · Compatibilidade com aplicativos

- [ ] Publicar uma matriz com versões e resultados para Foot, Fuzzel, Thunar, Firefox em Wayland e um aplicativo Qt nativo. Incluir pop-ups, diálogos, copiar e colar entre aplicativos e fechamento do cliente focado.
- [ ] Conferir foco após fechar o launcher, restrições de tamanho e pedidos de tela cheia pelo cliente. Distinguir o comportamento do atalho Super+F e registrar diferenças entre os backends.
- [ ] Verificar gestos no touchpad com o fork e a navegação equivalente por teclado nas duas variantes. Criar testes de regressão para os problemas encontrados que possam ser simulados.

**Saída** — Cada cenário tem resultado e passos de reprodução. Nenhum aplicativo da matriz causa queda do compositor, janela inacessível ou perda persistente de entrada.

## 0.9 · Congelar a interface e validar a distribuição

- [ ] Documentar o que será mantido na série 1.x para CLI, variáveis de ambiente, configuração em C e comunicação com a sweetbar. Incluir exemplos de troca de teclado, terminal e atalhos e instruções de migração.
- [ ] Gerar o pacote com `make dist`, extrair em diretório limpo e compilar as duas variantes sem rede, com dependências de sistema instaladas. Testar instalação e remoção em `DESTDIR` temporário e conferir arquivos e licenças.
- [ ] Comparar cinco execuções de `make bench` por variante com a 0.1.1 na mesma máquina. Registrar medianas de RSS e CPU por troca de foco. Investigar pioras acima de 10%. Avaliar fluidez em monitor físico separadamente.

**Saída** — Uma instalação feita a partir do pacote abre uma sessão utilizável seguindo apenas o README. Publicar as limitações conhecidas e os resultados das medições.

## 1.0-rc → 1.0 · Critério de lançamento

- [ ] Usar a candidata por pelo menos sete dias de trabalho, incluindo sessões com um e dois monitores. Repetir os roteiros de hardware da 0.3 e 0.4.
- [ ] Resolver todos os bloqueadores conhecidos no escopo suportado. São bloqueadores as quedas, travamentos, janelas irrecuperáveis, perda de entrada, falha ao devolver o controle ao TTY e regressões nas interfaces prometidas.
- [ ] Reexecutar `make check-both` e a validação do pacote no commit final. Conferir que Makefile, README, `mare -v` e a tag indicam a mesma versão.

**Saída** — Publicar a 1.0 com o pacote verificado, notas de versão, matriz de compatibilidade e limitações. Se uma correção alterar o comportamento durante a fase RC, repetir os cenários afetados antes de liberar.

## Fora do escopo obrigatório

Xwayland, configuração com recarga em tempo real, animações adicionais e restauração automática da disposição original ao reconectar um monitor podem evoluir depois da 1.0. A configuração por cabeçalhos continua válida desde que o processo de alteração e recompilação esteja documentado.
