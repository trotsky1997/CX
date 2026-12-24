;;; eglot-cxlsp.el --- Local CX language service configuration -*- lexical-binding: t; -*-
;; SPDX-License-Identifier: Apache-2.0
(with-eval-after-load 'eglot
  (add-to-list 'eglot-server-programs
               '((c-mode c-ts-mode c++-mode c++-ts-mode) . ("cx" "lsp"))))
;; The standalone component can instead be selected explicitly:
;; (add-to-list 'eglot-server-programs
;;              '((c-mode c-ts-mode c++-mode c++-ts-mode) . ("cxlsp" "--stdio")))
